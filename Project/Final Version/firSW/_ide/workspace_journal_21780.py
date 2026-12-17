# 2026-12-10T09:21:58.247232900
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/firSW")

platform = client.get_component(name="platform_fir")
status = platform.update_hw(hw_design = "$COMPONENT_LOCATION/../system_wrapper_v1.xsa")

status = platform.build()

status = platform.build()

comp = client.get_component(name="fir_app")
comp.build()

status = comp.clean()

status = platform.build()

comp.build()

vitis.dispose()

vitis.dispose()

