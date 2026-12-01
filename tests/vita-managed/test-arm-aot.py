"""Exercise a real out-of-range ARM call and its retained ELF relocation."""
import importlib.util
import os
import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("prepare_arm_aot", root / "tools/prepare-arm-aot.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
sdk = pathlib.Path(os.environ.get("VITASDK", root / "tools/vitasdk"))
with tempfile.TemporaryDirectory(prefix="arm-aot-", dir=root / "work") as temp:
    work = pathlib.Path(temp)
    source = work / "input.s"
    source.write_text(".text\n.arm\n.Lm_0:\nbl .Lp_1\nbl ut_1\n.space 40000000\n.Lp_1:\nbx lr\n.local ut_1\nut_1:\nbx lr\n")
    gcc = str(sdk / "bin/arm-vita-eabi-gcc")
    before = subprocess.run([gcc, "-marm", "-c", str(source), "-o", str(work / "before.o")], capture_output=True, text=True)
    assert before.returncode != 0 and "branch out of range" in before.stderr
    prepared = work / "output.s"
    assert module.prepare(source, prepared, "Check") == 2
    assert ".space 40000000" in prepared.read_text()
    obj = work / "after.o"
    subprocess.run([gcc, "-marm", "-c", str(prepared), "-o", str(obj)], check=True)
    relocations = subprocess.check_output([str(sdk / "bin/arm-vita-eabi-readelf"), "-rW", str(obj)], text=True)
    assert "R_ARM_CALL" in relocations and "Check_aot_Lp_1" in relocations
    assert "Check_aot_ut_1" in relocations
    assert "THM" not in relocations
    source.write_text(".text\nbl .Lp_1\n")
    try:
        module.prepare(source, prepared, "Check")
        raise AssertionError("Undefined branch target accepted")
    except ValueError:
        pass
print("ARM AOT relocation checks passed")
