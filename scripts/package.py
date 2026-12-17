"""Package a compiled ESP32-S3 factory image and individual flashing files."""
import hashlib, json, os, shutil, subprocess, sys
from pathlib import Path
root = Path(__file__).resolve().parents[1]
build = root / ".pio/build/t_embed_cc1101"
core = Path(os.environ.get("PLATFORMIO_CORE_DIR", str(Path.home()/".platformio")))
tools = core / "packages"
esptool = tools / "tool-esptoolpy/esptool.py"
if not esptool.exists():
    raise SystemExit("PlatformIO esptool.py not found")
out = root / "artifacts"
out.mkdir(exist_ok=True)
parts = [(0x0,build/"bootloader.bin"),(0x8000,build/"partitions.bin"),
         (0xe000,tools/"framework-arduinoespressif32/tools/partitions/boot_app0.bin"),
         (0x10000,build/"firmware.bin")]
for offset, file in parts:
    if not file.is_file() or file.stat().st_size == 0:
        raise SystemExit(f"Missing compiled segment: {file}")
    shutil.copyfile(file,out/file.name)
merged = out/"OBSIDIAN-OS-v0.1.0-factory.bin"
cmd=[sys.executable,str(esptool),"--chip","esp32s3","merge_bin","-o",str(merged),"--flash_mode","qio","--flash_size","16MB","--flash_freq","80m"]
for offset,file in parts: cmd += [hex(offset),str(file)]
subprocess.run(cmd,check=True)
subprocess.run([sys.executable,str(esptool),"--chip","esp32s3","image_info",str(build/"firmware.bin")],check=True)
manifest={"name":"OBSIDIAN OS","version":"0.1.0","builds":[{"chipFamily":"ESP32-S3","parts":[{"path":merged.name,"offset":0}]}]}
(out/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
(out/"SHA256SUMS.txt").write_text("".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in sorted(out.glob("*.bin"))))
print("Factory image:",merged)
