#!/usr/bin/env python3
"""
img_to_flash.py — 把图片转成 RGB565，通过 UART 写入 STM32 外挂 W25Q64

输入规则：
  - 共 GIF_COUNT × FRAME_COUNT = 25 张图片（5组 × 5帧）
  - 按顺序传入：第1组的5张，第2组的5张，...，第5组的5张
  - 每张图片自动缩放到 240×320

用法：
  python3 gif_to_flash.py 1-1.png 1-2.png ... 5-5.png
  或直接运行（默认读取 /Volumes/Mac DS - Data/Users/photo/N-M.png）：
  python3 gif_to_flash.py --dry-run

可选参数：
    --port      串口设备，默认 /dev/cu.wchusbserial1140
    --baud      波特率，默认 115200
    --dry-run   只生成 flash_data.bin，不实际发送
"""

import argparse, struct, sys, time
from pathlib import Path

try:
    from PIL import Image
except ImportError:
    print("缺少 Pillow，请运行: pip install Pillow"); sys.exit(1)

# ── 与固件 w25qxx.h 保持一致 ──────────────────────────────────────
GIF_COUNT       = 5
FRAME_COUNT     = 5
WIDTH           = 240
HEIGHT          = 320
FRAME_SIZE_RAW  = WIDTH * HEIGHT * 2
FRAME_SIZE_STOR = ((FRAME_SIZE_RAW + 4095) // 4096) * 4096
CHUNK_SIZE      = 4096
TOTAL_IMAGES    = GIF_COUNT * FRAME_COUNT   # 25
ACK = b'\x06'
NAK = b'\x15'
# ─────────────────────────────────────────────────────────────────

def img_to_rgb565(path):
    with Image.open(path) as img:
        try: img.seek(0)
        except: pass
        frame = img.convert('RGB').resize((WIDTH, HEIGHT), Image.LANCZOS)
    buf = bytearray(FRAME_SIZE_RAW)
    pixels = frame.load()
    idx = 0
    for y in range(HEIGHT):
        for x in range(WIDTH):
            r, g, b = pixels[x, y]
            v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            buf[idx]   = (v >> 8) & 0xFF
            buf[idx+1] = v & 0xFF
            idx += 2
    return bytes(buf)

def crc16_ccitt(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if (crc & 0x8000) else (crc << 1)
        crc &= 0xFFFF
    return crc

def send_chunk(ser, addr, data, retries=3):
    crc = crc16_ccitt(data)
    pkt = (b'\xAA'
           + bytes([(addr>>16)&0xFF,(addr>>8)&0xFF,addr&0xFF])
           + struct.pack('>H', len(data))
           + data + struct.pack('>H', crc))
    for attempt in range(retries):
        ser.write(pkt)
        resp = ser.read(1)
        if resp == ACK: return True
        print(f"\n  重试{attempt+1} @ 0x{addr:06X} (收到{resp!r})")
    return False

def run(args):
    paths = args.images
    if len(paths) != TOTAL_IMAGES:
        print(f"错误：需要 {TOTAL_IMAGES} 张图片，收到 {len(paths)} 张"); sys.exit(1)

    print(f"转换 {TOTAL_IMAGES} 张图片 → RGB565 ({WIDTH}×{HEIGHT})...\n")
    all_frames = []
    for i in range(GIF_COUNT):
        group = []
        for j in range(FRAME_COUNT):
            n = i * FRAME_COUNT + j
            sys.stdout.write(f"  [{n+1:2d}/{TOTAL_IMAGES}] 组{i+1}帧{j+1} {Path(paths[n]).name} ...")
            sys.stdout.flush()
            group.append(img_to_rgb565(paths[n]))
            print(f"  → 0x{(i*FRAME_COUNT+j)*FRAME_SIZE_STOR:06X}")
        all_frames.append(group)
    print()

    if args.dry_run:
        out = Path('flash_data.bin')
        total_bytes = TOTAL_IMAGES * FRAME_SIZE_STOR
        data = bytearray(b'\xFF' * total_bytes)
        for i, group in enumerate(all_frames):
            for j, frame in enumerate(group):
                addr = (i * FRAME_COUNT + j) * FRAME_SIZE_STOR
                data[addr:addr+FRAME_SIZE_RAW] = frame
        out.write_bytes(data)
        print(f"已生成 {out}（{total_bytes/1024/1024:.2f} MB）")
        print(f"布局：{GIF_COUNT}组 × {FRAME_COUNT}帧，每帧 {FRAME_SIZE_STOR//1024} KB")
        return

    import serial
    print(f"连接 {args.port} @ {args.baud} ...")
    try:
        ser = serial.Serial(args.port, args.baud, timeout=2)
    except Exception as e:
        print(f"串口打开失败: {e}"); sys.exit(1)

    time.sleep(0.3); ser.reset_input_buffer()
    print("发送握手 'GIF_PROG' ...")
    ser.write(b'GIF_PROG')
    resp = ser.read(6)
    if b'READY' not in resp:
        print(f"握手失败: {resp!r}\n确认：① 固件已烧录 ② BOOT0低 ③ 上电2s内运行此脚本")
        ser.close(); sys.exit(1)
    print("握手成功！开始传输...\n")

    total_chunks = TOTAL_IMAGES * (FRAME_SIZE_STOR // CHUNK_SIZE)
    done = 0; t0 = time.time(); ser.timeout = 5

    for i, group in enumerate(all_frames):
        for j, frame in enumerate(group):
            base = (i * FRAME_COUNT + j) * FRAME_SIZE_STOR
            offset = 0
            while offset < FRAME_SIZE_RAW:
                chunk = frame[offset:offset+CHUNK_SIZE]
                if len(chunk) < CHUNK_SIZE:
                    chunk += b'\xFF' * (CHUNK_SIZE - len(chunk))
                if not send_chunk(ser, base + offset, chunk):
                    print(f"\n传输失败！组{i+1}帧{j+1} offset {offset}")
                    ser.close(); sys.exit(1)
                offset += CHUNK_SIZE; done += 1
                elapsed = time.time() - t0
                eta = elapsed/done*(total_chunks-done) if done else 0
                sys.stdout.write(
                    f"\r  组{i+1}/帧{j+1}  {done/total_chunks*100:5.1f}%  "
                    f"已用:{elapsed:4.0f}s  剩余:{eta:4.0f}s   ")
                sys.stdout.flush()

    print()
    ser.write(b'\xFF' * 5)
    resp = ser.read(5)
    print(f"\n完成！耗时 {time.time()-t0:.0f}s，STM32 将自动复位")
    ser.close()

def main():
    PHOTO = "/Volumes/Mac DS - Data/Users/photo"
    default = [f"{PHOTO}/{g}-{f}.png" for g in range(1,6) for f in range(1,6)]
    parser = argparse.ArgumentParser(
        description=f'图片→RGB565→W25Q64（{GIF_COUNT}组×{FRAME_COUNT}帧={TOTAL_IMAGES}张）')
    parser.add_argument('images', nargs='*', default=default,
        help=f'按顺序传入 {TOTAL_IMAGES} 张图片（不传则用默认路径）')
    parser.add_argument('--port', default='/dev/cu.wchusbserial1140')
    parser.add_argument('--baud', type=int, default=115200)
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    if not args.dry_run:
        try: import serial
        except ImportError:
            print("缺少 pyserial: pip install pyserial"); sys.exit(1)
    run(args)

if __name__ == '__main__':
    main()
