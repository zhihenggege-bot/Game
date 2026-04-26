#!/bin/bash
# STM32F411 烧录脚本 (JLink SWD)

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build/Debug"
ELF_FILE="$BUILD_DIR/Game.elf"

# 检查 ELF 文件是否存在
if [ ! -f "$ELF_FILE" ]; then
    echo "[错误] 未找到 ELF 文件: $ELF_FILE"
    echo "请先编译项目 (cmake --build build/Debug)"
    exit 1
fi

echo "===================================="
echo "  STM32F411 烧录 (JLink SWD)"
echo "===================================="
echo "  ELF: $ELF_FILE"
echo "===================================="

# 生成 JLink 命令脚本
JLINK_SCRIPT=$(mktemp /tmp/jlink_flash_XXXXXX.jlink)
cat > "$JLINK_SCRIPT" <<EOF
si SWD
speed 4000
device STM32F411CE
connect
halt
erase
loadfile "$ELF_FILE" 0x08000000
r
g
exit
EOF

# 执行烧录，检测错误关键词
JLINK_OUTPUT=$(JLinkExe -autoconnect 1 -if SWD -speed 4000 -device STM32F411CE -commandfile "$JLINK_SCRIPT" 2>&1)
echo "$JLINK_OUTPUT"
rm -f "$JLINK_SCRIPT"

if echo "$JLINK_OUTPUT" | grep -q "Error occurred\|Failed to initialize DAP\|Could not connect\|CPU could not be halted\|Failed to halt\|Unspecified error\|Failed to prepare"; then
    echo ""
    echo "[错误] 烧录失败！"
    exit 1
fi
