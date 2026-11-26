# 2026-11-23T11:11:33.750175900
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/Lab5SW")

comp = client.create_app_component(name="rtos_app",platform = "$COMPONENT_LOCATION/../platform_freeRTOS/export/platform_freeRTOS/platform_freeRTOS.xpfm",domain = "freertos_microblaze_0")

platform = client.get_component(name="platform_freeRTOS")
status = platform.build()

comp = client.get_component(name="rtos_app")
comp.build()

status = platform.build()

comp.build()

vitis.dispose()

