import hashlib
import os
import subprocess
import tarfile
import tempfile
import unittest

import helpers

SCRIPT = helpers.script("usr", "local", "bin", "mdeck-install-gpu-d3d")


class InstallGpuD3dTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = self.tmp.name
        self.home = os.path.join(self.root, "home")
        os.makedirs(self.home)
        self.tools = os.path.join(self.root, "tools")
        self.dest = os.path.join(self.root, "gpu-d3d")
        sarek = os.path.join(self.tools, "proton-armv8-test", "files", "lib", "wine", "dxvk-sarek")
        for target in ("i386-windows", "x86_64-windows", "aarch64-windows"):
            os.makedirs(os.path.join(sarek, target))
            path = os.path.join(sarek, target, "d3d11.dll")
            with open(path, "wb") as f:
                f.write(b"old")
            os.chmod(path, 0o555)
        self.sarek = sarek

    def pack(self, version, arches=("x32", "x64")):
        src = os.path.join(self.root, "pack-src-%s" % version)
        os.makedirs(os.path.join(src, "gpu-d3d", "panvk"), exist_ok=True)
        with open(os.path.join(src, "gpu-d3d", "panvk", "libvulkan_panfrost.so"), "wb") as f:
            f.write(b"lib")
        with open(os.path.join(src, "gpu-d3d", "panvk", "icd.json.in"), "w") as f:
            f.write('{"library_path": "@DIR@/panvk/libvulkan_panfrost.so"}')
        for arch in arches:
            os.makedirs(os.path.join(src, "gpu-d3d", "sarek", arch), exist_ok=True)
            with open(os.path.join(src, "gpu-d3d", "sarek", arch, "d3d11.dll"), "wb") as f:
                f.write(("new-%s-%s" % (version, arch)).encode())
        archive = os.path.join(self.root, "pack-%s.tar.xz" % version)
        with tarfile.open(archive, "w:xz") as tar:
            tar.add(os.path.join(src, "gpu-d3d"), arcname="gpu-d3d")
        conf = os.path.join(self.root, "gpu-d3d.conf")
        with open(conf, "w") as f:
            f.write("GPU_D3D_VERSION=%s\nGPU_D3D_URL=file://%s\nGPU_D3D_SHA256=%s\n" % (version, archive.replace(os.sep, "/"), hashlib.sha256(open(archive, "rb").read()).hexdigest()))
        return conf

    def run_script(self, conf, *args, arm64ec="0"):
        env = dict(os.environ, HOME=self.home, MDECK_GPU_D3D_CONF=conf, MDECK_GPU_D3D_DIR=self.dest, MDECK_COMPAT_TOOLS=self.tools,
                   MDECK_D3D_ARM64EC=arm64ec)
        return subprocess.run(["bash", SCRIPT, *args], env=env, capture_output=True, text=True)

    def dll(self, target):
        return open(os.path.join(self.sarek, target, "d3d11.dll"), "rb").read()

    def test_installs_the_pack_and_replaces_the_dlls_of_each_flavour(self):
        conf = self.pack("1")
        self.assertNotEqual(self.run_script(conf, "--check").returncode, 0)
        result = self.run_script(conf)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.run_script(conf, "--check").returncode, 0)
        self.assertEqual(self.dll("i386-windows"), b"new-1-x32")
        self.assertEqual(self.dll("x86_64-windows"), b"new-1-x64")
        self.assertEqual(self.dll("aarch64-windows"), b"new-1-x64")
        # packs up to version 2 also carry a PanVK build; games use the system Mesa's instead
        self.assertFalse(os.path.exists(os.path.join(self.dest, "panvk")))

    def test_an_arm64ec_build_takes_the_aarch64_slot_when_asked(self):
        conf = self.pack("2", arches=("x32", "x64", "arm64ec"))
        result = self.run_script(conf, arm64ec="1")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.dll("i386-windows"), b"new-2-x32")
        self.assertEqual(self.dll("x86_64-windows"), b"new-2-x64")
        self.assertEqual(self.dll("aarch64-windows"), b"new-2-arm64ec")

    def test_the_x64_build_stays_the_default_and_switching_reapplies(self):
        conf = self.pack("2", arches=("x32", "x64", "arm64ec"))
        self.assertEqual(self.run_script(conf).returncode, 0)
        self.assertEqual(self.dll("aarch64-windows"), b"new-2-x64")
        self.assertEqual(self.run_script(conf, arm64ec="1").returncode, 0)
        self.assertEqual(self.dll("aarch64-windows"), b"new-2-arm64ec")
        self.assertEqual(self.run_script(conf).returncode, 0)
        self.assertEqual(self.dll("aarch64-windows"), b"new-2-x64")

    def test_a_second_run_does_nothing_and_a_new_version_replaces_everything(self):
        conf = self.pack("1")
        self.run_script(conf)
        again = self.run_script(conf)
        self.assertNotIn("installed", again.stdout)
        self.assertNotIn("replaced", again.stdout)
        conf = self.pack("2")
        self.assertNotEqual(self.run_script(conf, "--check").returncode, 0)
        self.assertEqual(self.run_script(conf).returncode, 0)
        self.assertEqual(self.dll("aarch64-windows"), b"new-2-x64")
        self.assertEqual(open(os.path.join(self.dest, "VERSION")).read().strip(), "2")

    def test_a_pack_that_fails_its_checksum_is_not_installed(self):
        conf = self.pack("1")
        text = open(conf).read().replace(text_sha(conf), "0" * 64)
        open(conf, "w").write(text)
        self.assertNotEqual(self.run_script(conf).returncode, 0)
        self.assertFalse(os.path.exists(self.dest))
        self.assertEqual(self.dll("i386-windows"), b"old")


def text_sha(conf):
    for line in open(conf):
        if line.startswith("GPU_D3D_SHA256="):
            return line.split("=", 1)[1].strip()


if __name__ == "__main__":
    unittest.main()
