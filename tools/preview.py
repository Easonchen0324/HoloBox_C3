"""把主机 C 渲染器输出的 RGB565 画面保存为 12 秒动图，所有天气和时间为演示值。"""
from pathlib import Path
import subprocess
from PIL import Image

frames = []
for phase in range(120):
    subprocess.run(['build/preview.exe',str(phase)],check=True)
    with Image.open('build/display.ppm') as frame:
        frames.append(frame.copy())
frames[8].save('build/clock-preview.png')
frames[0].save('build/clock-preview.gif',save_all=True,append_images=frames[1:],
               loop=0,duration=100,disposal=1)
with Image.open('build/clock-preview.gif') as result:
    assert result.n_frames==120 and result.size==(240,240)
