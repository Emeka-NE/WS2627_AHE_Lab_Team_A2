# 2026-11-23T13:34:59.281886200
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/Lab5SW")

platform = client.get_component(name="platform_freeRTOS")
status = platform.build()

comp = client.get_component(name="rtos_app")
comp.build()

status = platform.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

