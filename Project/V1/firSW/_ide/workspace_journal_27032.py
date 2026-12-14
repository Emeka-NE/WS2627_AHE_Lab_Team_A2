# 2026-12-10T10:13:10.437287400
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/firSW")

comp = client.get_component(name="fir_app")
status = comp.clean()

platform = client.get_component(name="platform_fir")
status = platform.update_hw(hw_design = "$COMPONENT_LOCATION/../system_wrapper_v1.xsa")

status = platform.build()

status = comp.clean()

status = platform.build()

comp.build()

status = comp.clean()

status = platform.build()

status = platform.build()

vitis.dispose()

