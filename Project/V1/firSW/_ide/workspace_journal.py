# 2026-12-10T10:44:11.688898300
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/firSW")

platform = client.get_component(name="platform_fir")
status = platform.build()

status = platform.update_hw(hw_design = "$COMPONENT_LOCATION/../system_wrapper.xsa")

status = platform.build()

comp = client.get_component(name="fir_app")
status = comp.clean()

status = platform.build()

comp.build()

