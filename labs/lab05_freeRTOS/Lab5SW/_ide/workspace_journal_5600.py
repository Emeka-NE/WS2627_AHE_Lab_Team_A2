# 2026-11-21T13:30:49.633587500
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/Lab5SW")

advanced_options = client.create_advanced_options_dict(dt_overlay="0")

platform = client.create_platform_component(name = "platform_freeRTOS",hw_design = "$COMPONENT_LOCATION/../lab5.xsa",os = "freertos",cpu = "microblaze_0",domain_name = "freertos_microblaze_0",generate_dtb = False,advanced_options = advanced_options)

platform = client.get_component(name="platform_freeRTOS")
status = platform.build()

domain = platform.get_domain(name="freertos_microblaze_0")

status = domain.set_config(option = "os", param = "freertos_tick_rate", value = "1000")

status = domain.set_config(option = "os", param = "freertos_total_heap_size", value = "0*")

status = domain.set_config(option = "os", param = "freertos_total_heap_size", value = "0")

status = domain.set_config(option = "os", param = "freertos_total_heap_size", value = "0x200000")

status = platform.build()

comp = client.create_app_component(name="rtos_hello",platform = "$COMPONENT_LOCATION/../platform_freeRTOS/export/platform_freeRTOS/platform_freeRTOS.xpfm",domain = "freertos_microblaze_0")

status = platform.build()

comp = client.get_component(name="rtos_hello")
comp.build()

status = platform.build()

comp.build()

