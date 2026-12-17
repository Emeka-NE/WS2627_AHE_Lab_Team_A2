# 2026-12-07T12:53:27.370150
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/firSW")

platform = client.get_component(name="platform_fir")
status = platform.build()

status = platform.build()

comp = client.get_component(name="fir_app")
comp.build()

vitis.dispose()

vitis.dispose()

