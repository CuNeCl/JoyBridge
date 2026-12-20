#!/system/bin/sh
# JoyBridge evdev 设备扫描集成测试（需 root）
# 用法: adb push tests/integration/test_evdev.sh /data/local/tmp/ && adb shell su -c "sh /data/local/tmp/test_evdev.sh"
set -u
DAEMON=${DAEMON:-/data/local/tmp/joybridge/bin/joybridge-daemon}
SOCKET=${SOCKET:-joybridge-daemon-v1}

fail() { echo "FAIL: $1"; exit 1; }

[ -x "$DAEMON" ] || fail "缺少 daemon 可执行文件: $DAEMON（请先由 APK 部署或手动 push）"

OUT=$("$DAEMON" --diagnostics 2>&1)
echo "$OUT" | grep -q "Root: Available" || fail "Root 不可用或诊断失败"
echo "$OUT" | grep -q "Input devices:" || fail "未输出输入设备列表"
echo "$OUT" | grep -q "SELinux:" || fail "未输出 SELinux 状态"

COUNT=$(echo "$OUT" | grep -c "^  \[[0-9]*\] /dev/input/event")
[ "$COUNT" -gt 0 ] || fail "未扫描到任何 /dev/input/event* 设备"
echo "PASS: 扫描到 $COUNT 个 evdev 输入设备"
echo "$OUT" | grep -A2 "Controllers:" | head -n 4
exit 0
