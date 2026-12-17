# 2026-11-30T14:23:37.782082500
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/firSW")

advanced_options = client.create_advanced_options_dict(dt_overlay="0")

platform = client.create_platform_component(name = "platform_fir",hw_design = "$COMPONENT_LOCATION/../system_wrapper.xsa",os = "freertos",cpu = "microblaze_0",domain_name = "freertos_microblaze_0",generate_dtb = False,advanced_options = advanced_options)

platform = client.get_component(name="platform_fir")
status = platform.build()

comp = client.create_app_component(name="fir_app",platform = "$COMPONENT_LOCATION/../platform_fir/export/platform_fir/platform_fir.xpfm",domain = "freertos_microblaze_0",template = "freertos_hello_world")

status = platform.build()

comp = client.get_component(name="fir_app")
comp.build()

