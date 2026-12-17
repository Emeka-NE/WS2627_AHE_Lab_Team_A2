# 2026-12-17T09:32:19.286446600
import vitis

client = vitis.create_client()
client.set_workspace(path="D:/firSW")

platform = client.get_component(name="platform_fir")
status = platform.build()

comp = client.get_component(name="fir_app")
comp.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

status = platform.build()

comp.build()

