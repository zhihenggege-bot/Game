#!/usr/bin/env python3
"""
串口助手
支持：HEX / ASCII 收发、时间戳、快捷帧、收发计数
依赖：pip install pyserial
"""

import tkinter as tk
from tkinter import ttk, scrolledtext, messagebox
import serial
import serial.tools.list_ports
import threading
import time


class SerialAssistant:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("串口助手")
        self.root.geometry("760x620")
        self.root.resizable(True, True)

        self.ser: serial.Serial | None = None
        self.running = False
        self.rx_count = 0
        self.tx_count = 0

        self._build_ui()
        self._refresh_ports()

    # ─────────────────────────────────────────────────────────────
    # UI 构建
    # ─────────────────────────────────────────────────────────────
    def _build_ui(self):
        # ── 顶部：串口配置 ──
        cfg = tk.Frame(self.root, padx=6, pady=4)
        cfg.pack(fill=tk.X)

        tk.Label(cfg, text="串口:").pack(side=tk.LEFT)
        self.port_var = tk.StringVar()
        self.port_cb = ttk.Combobox(cfg, textvariable=self.port_var,
                                     width=18, state="readonly")
        self.port_cb.pack(side=tk.LEFT, padx=(0, 4))
        tk.Button(cfg, text="刷新", command=self._refresh_ports,
                  width=4).pack(side=tk.LEFT, padx=(0, 10))

        tk.Label(cfg, text="波特率:").pack(side=tk.LEFT)
        self.baud_var = tk.StringVar(value="115200")
        ttk.Combobox(cfg, textvariable=self.baud_var, width=8, state="readonly",
                     values=["4800","9600","19200","38400","57600",
                              "115200","230400","460800","921600"]
                     ).pack(side=tk.LEFT, padx=(0, 10))

        tk.Label(cfg, text="数据位:").pack(side=tk.LEFT)
        self.bits_var = tk.StringVar(value="8")
        ttk.Combobox(cfg, textvariable=self.bits_var, width=3, state="readonly",
                     values=["5","6","7","8"]).pack(side=tk.LEFT, padx=(0, 6))

        tk.Label(cfg, text="校验:").pack(side=tk.LEFT)
        self.par_var = tk.StringVar(value="None")
        ttk.Combobox(cfg, textvariable=self.par_var, width=6, state="readonly",
                     values=["None","Even","Odd"]).pack(side=tk.LEFT, padx=(0, 6))

        tk.Label(cfg, text="停止位:").pack(side=tk.LEFT)
        self.stop_var = tk.StringVar(value="1")
        ttk.Combobox(cfg, textvariable=self.stop_var, width=4, state="readonly",
                     values=["1","1.5","2"]).pack(side=tk.LEFT, padx=(0, 10))

        self.conn_btn = tk.Button(cfg, text="打开串口", command=self._toggle_connect,
                                  width=8, bg="#4CAF50", fg="white",
                                  font=("", 9, "bold"), relief=tk.RAISED)
        self.conn_btn.pack(side=tk.LEFT, padx=(0, 8))

        self.status_lbl = tk.Label(cfg, text="● 未连接", fg="red")
        self.status_lbl.pack(side=tk.LEFT)

        # ── 接收区 ──
        rx_frame = tk.LabelFrame(self.root, text="接收区", padx=4, pady=4)
        rx_frame.pack(fill=tk.BOTH, expand=True, padx=6, pady=(0, 4))

        self.rx_text = scrolledtext.ScrolledText(
            rx_frame, height=16, font=("Courier", 10),
            bg="#1e1e1e", fg="#d4d4d4", insertbackground="white",
            state=tk.DISABLED)
        self.rx_text.pack(fill=tk.BOTH, expand=True)
        self.rx_text.tag_configure("tx", foreground="#7ec8e3")
        self.rx_text.tag_configure("err", foreground="#f48771")

        rx_ctrl = tk.Frame(rx_frame)
        rx_ctrl.pack(fill=tk.X, pady=(4, 0))

        self.rx_hex_var = tk.BooleanVar(value=False)
        tk.Checkbutton(rx_ctrl, text="HEX 显示",
                       variable=self.rx_hex_var).pack(side=tk.LEFT)

        self.timestamp_var = tk.BooleanVar(value=True)
        tk.Checkbutton(rx_ctrl, text="时间戳",
                       variable=self.timestamp_var).pack(side=tk.LEFT)

        self.rx_count_var = tk.StringVar(value="收: 0 B")
        tk.Label(rx_ctrl, textvariable=self.rx_count_var).pack(side=tk.LEFT, padx=8)

        tk.Button(rx_ctrl, text="清空", command=self._clear_rx,
                  width=6).pack(side=tk.RIGHT)

        # ── 发送区 ──
        tx_frame = tk.LabelFrame(self.root, text="发送区", padx=4, pady=4)
        tx_frame.pack(fill=tk.X, padx=6, pady=(0, 6))

        self.tx_entry = tk.Entry(tx_frame, font=("Courier", 11))
        self.tx_entry.pack(fill=tk.X, pady=(0, 4))
        self.tx_entry.bind("<Return>", lambda _: self._send())

        tx_ctrl = tk.Frame(tx_frame)
        tx_ctrl.pack(fill=tk.X)

        self.tx_hex_var = tk.BooleanVar(value=True)
        tk.Checkbutton(tx_ctrl, text="HEX 发送",
                       variable=self.tx_hex_var).pack(side=tk.LEFT)

        self.crlf_var = tk.BooleanVar(value=False)
        tk.Checkbutton(tx_ctrl, text="附加 \\r\\n",
                       variable=self.crlf_var).pack(side=tk.LEFT)

        self.tx_count_var = tk.StringVar(value="发: 0 B")
        tk.Label(tx_ctrl, textvariable=self.tx_count_var).pack(side=tk.LEFT, padx=8)

        tk.Button(tx_ctrl, text="发 送", command=self._send,
                  width=8, bg="#2196F3", fg="white",
                  font=("", 9, "bold")).pack(side=tk.RIGHT)

        # 快捷帧按钮（对应当前项目协议）
        preset_row = tk.Frame(tx_frame)
        preset_row.pack(fill=tk.X, pady=(6, 0))
        tk.Label(preset_row, text="快捷帧:").pack(side=tk.LEFT)
        presets = [
            ("READY",    "AA A5 5A 55"),
            ("START G1", "AA 02 01 55"),
            ("START G2", "AA 02 02 55"),
            ("START G3", "AA 02 03 55"),
            ("START G4", "AA 02 04 55"),
            ("ALL DONE", "AA 02 05 55"),
        ]
        for label, frame_hex in presets:
            tk.Button(preset_row, text=label, relief=tk.GROOVE, padx=5,
                      command=lambda h=frame_hex: self._fill_and_send(h)
                      ).pack(side=tk.LEFT, padx=2)

    # ─────────────────────────────────────────────────────────────
    # 串口操作
    # ─────────────────────────────────────────────────────────────
    _PARITY = {
        "None":  serial.PARITY_NONE,
        "Even":  serial.PARITY_EVEN,
        "Odd":   serial.PARITY_ODD,
    }

    def _refresh_ports(self):
        ports = [p.device for p in serial.tools.list_ports.comports()]
        self.port_cb["values"] = ports
        if ports and not self.port_var.get():
            self.port_var.set(ports[0])

    def _toggle_connect(self):
        if self.ser and self.ser.is_open:
            self._disconnect()
        else:
            self._connect()

    def _connect(self):
        try:
            self.ser = serial.Serial(
                port=self.port_var.get(),
                baudrate=int(self.baud_var.get()),
                bytesize=int(self.bits_var.get()),
                parity=self._PARITY[self.par_var.get()],
                stopbits=float(self.stop_var.get()),
                timeout=0.05,
            )
            self.running = True
            threading.Thread(target=self._rx_loop, daemon=True).start()
            self.conn_btn.config(text="关闭串口", bg="#f44336")
            self.status_lbl.config(
                text=f"● 已连接  {self.port_var.get()} @ {self.baud_var.get()}",
                fg="#4CAF50")
        except Exception as exc:
            messagebox.showerror("连接失败", str(exc))

    def _disconnect(self):
        self.running = False
        if self.ser:
            try:
                self.ser.close()
            except Exception:
                pass
            self.ser = None
        self.conn_btn.config(text="打开串口", bg="#4CAF50")
        self.status_lbl.config(text="● 未连接", fg="red")

    # ─────────────────────────────────────────────────────────────
    # 接收线程
    # ─────────────────────────────────────────────────────────────
    def _rx_loop(self):
        buf = bytearray()
        last_ts = time.time()
        while self.running:
            try:
                if self.ser and self.ser.in_waiting:
                    chunk = self.ser.read(self.ser.in_waiting)
                    buf.extend(chunk)
                    last_ts = time.time()
                else:
                    # 50ms 静默后刷出缓冲
                    if buf and (time.time() - last_ts) >= 0.05:
                        data = bytes(buf)
                        buf.clear()
                        self.root.after(0, self._append_rx, data)
                    time.sleep(0.01)
            except Exception:
                break

    def _append_rx(self, data: bytes):
        self.rx_count += len(data)
        self.rx_count_var.set(f"收: {self.rx_count} B")

        text = (" ".join(f"{b:02X}" for b in data)
                if self.rx_hex_var.get()
                else data.decode("utf-8", errors="replace"))
        prefix = f"[{time.strftime('%H:%M:%S')}] " if self.timestamp_var.get() else ""
        self._write_rx(prefix + text + "\n")

    def _write_rx(self, text: str, tag: str | None = None):
        self.rx_text.config(state=tk.NORMAL)
        self.rx_text.insert(tk.END, text, (tag,) if tag else ())
        self.rx_text.see(tk.END)
        self.rx_text.config(state=tk.DISABLED)

    def _clear_rx(self):
        self.rx_text.config(state=tk.NORMAL)
        self.rx_text.delete("1.0", tk.END)
        self.rx_text.config(state=tk.DISABLED)
        self.rx_count = 0
        self.rx_count_var.set("收: 0 B")

    # ─────────────────────────────────────────────────────────────
    # 发送
    # ─────────────────────────────────────────────────────────────
    def _send(self):
        if not self.ser or not self.ser.is_open:
            messagebox.showwarning("未连接", "请先打开串口")
            return
        raw = self.tx_entry.get().strip()
        if not raw:
            return
        try:
            if self.tx_hex_var.get():
                data = bytes(int(x, 16) for x in raw.split())
            else:
                data = raw.encode("utf-8")
                if self.crlf_var.get():
                    data += b"\r\n"
            self.ser.write(data)
            self.tx_count += len(data)
            self.tx_count_var.set(f"发: {self.tx_count} B")
            hex_echo = " ".join(f"{b:02X}" for b in data)
            self._write_rx(f"[TX] {hex_echo}\n", tag="tx")
        except ValueError as exc:
            messagebox.showerror("格式错误", f"HEX 解析失败:\n{exc}")

    def _fill_and_send(self, hex_str: str):
        self.tx_entry.delete(0, tk.END)
        self.tx_entry.insert(0, hex_str)
        self.tx_hex_var.set(True)
        self._send()


# ─────────────────────────────────────────────────────────────────
if __name__ == "__main__":
    root = tk.Tk()
    SerialAssistant(root)
    root.mainloop()
