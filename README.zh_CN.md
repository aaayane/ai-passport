<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# Deadline Tide / 期限潮汐

Deadline Tide 是一个离线优先的 AI Passport 玩法，用逐渐升高的潮水表达临近期限，而不是持续跳动的精确倒计时。

## 当前固件范围

第一阶段固件包含：

- 首次启动使用内置示例任务，网页同步成功后由完整任务快照替换。
- 隐私感知的标题显示：完整标题、仅类别、仅忙碌或不展示。
- 默认显示最临近的未完成公开任务。
- UP/DOWN 临时浏览，8 秒后自动返回最临近任务。
- OK 单击返回最临近任务。
- OK 双击进入任务详情。
- 详情页 OK 单击进入完成确认，再次单击完成任务。
- OK 长按继续遵循仓库全局规则，返回 demo 菜单。
- 完成状态通过工作任务写入独立 NVS namespace。
- 电量计可用时在顶部显示电量百分比。
- 主机测试覆盖潮位阶段、排序、循环、隐藏任务和隐私标题。

当前固件已实现带物理授权窗口的 Web Bluetooth 任务同步。配套网页中的日历授权仍是模拟；真实飞书日历授权是下一步后端集成。

## 蓝牙同步

1. 在设备进入 `Tide`。
2. 长按 UP，直到屏幕显示 `SYNC READY`。
3. 用桌面 Chrome/Edge 或 Android Chrome，通过 HTTPS 或 localhost 打开配置网页。
4. 选择 `DeadlineTide`，发送最多 8 条经过隐私过滤的任务。
5. 设备完成 CRC32 校验和 NVS 持久化后，网页才显示同步成功。

授权窗口 60 秒后关闭。“不展示”任务不会发送。当前字体仅支持 ASCII；中文完整标题会由配置器自动降级为英文类别。

## 按键

| 状态 | UP 单击 | DOWN 单击 | OK 单击 | OK 双击 | OK 长按 |
| --- | --- | --- | --- | --- | --- |
| 主屏 | 上一个公开任务 | 下一个公开任务 | 返回最临近任务 | 打开详情 | 返回菜单 |
| 详情 | 返回主屏 | 返回主屏 | 打开完成确认 | 无操作 | 返回菜单 |
| 完成确认 | 取消 | 取消 | 完成任务 | 无操作 | 返回菜单 |

## 构建与验证

项目遵循上游 AI Passport 约束：ESP32-C3、8 MB Flash、无 PSRAM、ESP-IDF 5.5.3。

```bash
./tools/validate.sh --static
./tools/validate.sh --firmware
```

社区可安装产物为：

```text
build/FoloToy-AI-Passport-full.bin
```

不得把仅含应用的 `FoloToy-AI-Passport.bin` 作为社区安装文件上传。

## 使用官方 Web Flasher 安装

`./tools/validate.sh --firmware` 成功后，打开 AI Passport 官方 Web Flasher：

```text
https://ai-passport.folotoy.cn/tools/web-flasher/
```

1. 使用支持数据传输的 USB 线连接 AI Passport。
2. 在浏览器设备选择器中选择名称包含 `USB JTAG/serial debug unit` 的设备。
3. 选择 `build/FoloToy-AI-Passport-full.bin`。
4. 使用 460800 等波特率并开始写入。
5. 已有设备身份的机器不要开启整片擦除或“清除设备数据”。

浏览器在本地完成写入和校验，不会上传固件文件。`idf.py flash` 仅用于开发期增量调试，不是普通安装流程。

## 配套原型和产品需求

配套浏览器原型用于验证多任务编辑、电脑端甘特图、系统/飞书日历模拟导入和逐任务公开程度设置。它与固件仓库分开维护，保证这份兼容上游的源码可以独立使用。

## 当前验证状态

```text
仓库检查：PASS
Deadline Tide 主机测试：PASS
固件构建：PASS（ESP-IDF 5.5.3）
真机测试：NOT RUN（等待 Web Flasher 验证）
```
