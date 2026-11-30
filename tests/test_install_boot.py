"""The update install's boot-file step (install_boot in debug/initramfs/init): the card's model.txt stays, and extlinux.conf, which a card's
U-Boot from before model.txt boots, becomes the conf of the model the card names."""
import os
import re
import subprocess
import tempfile
import unittest

from helpers import ROOT

INIT = os.path.join(ROOT, "debug", "initramfs", "init")


def function_text():
    text = open(INIT, encoding="utf-8").read()
    m = re.search(r"^install_boot\(\) \{.*?^\}$", text, re.S | re.M)
    assert m, "install_boot not found in debug/initramfs/init"
    return m.group(0)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="") as f:
        f.write(text)


def read(path):
    with open(path, newline="") as f:
        return f.read()


class InstallBootTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.new = os.path.join(self.tmp.name, "new")
        self.card = os.path.join(self.tmp.name, "card")
        os.makedirs(self.card)

    def tearDown(self):
        self.tmp.cleanup()

    def release(self, models=True, model_txt="model=rg40xx-h\n"):
        """Boot files of a release: with per-model confs and model.txt, or (models=False) as releases before them were."""
        write(os.path.join(self.new, "KERNEL"), "new kernel")
        write(os.path.join(self.new, "initrd.cpio.gz"), "new initrd")
        write(os.path.join(self.new, "extlinux", "extlinux.conf"), "conf fallback")
        write(os.path.join(self.new, "dtbs", "a.dtb"), "dtb")
        if models:
            for m in ("rg40xx-h", "rg28xx", "rg35xx-sp"):
                write(os.path.join(self.new, "extlinux", m + ".conf"), "conf " + m)
                write(os.path.join(self.new, "extlinux", "ddr3", m + ".conf"), "conf ddr3 " + m)
            write(os.path.join(self.new, "dtbs", "ddr3", "a.dtb"), "dtb ddr3")
            write(os.path.join(self.new, "model.txt"), model_txt)

    def install(self):
        script = function_text() + '\ninstall_boot "$1" "$2"\n'
        subprocess.run(["bash", "-c", script, "install_boot", self.new.replace("\\", "/"), self.card.replace("\\", "/")], check=True)

    def card_file(self, *parts):
        return read(os.path.join(self.card, *parts))

    def test_the_cards_model_stays_and_its_conf_becomes_extlinux_conf(self):
        write(os.path.join(self.card, "model.txt"), "# comment\nmodel=rg35xx-sp\n")
        write(os.path.join(self.card, "KERNEL"), "old kernel")
        self.release()
        self.install()
        self.assertEqual(self.card_file("model.txt"), "# comment\nmodel=rg35xx-sp\n")
        self.assertEqual(self.card_file("KERNEL"), "new kernel")
        self.assertEqual(self.card_file("extlinux", "extlinux.conf"), "conf rg35xx-sp")
        self.assertEqual(self.card_file("extlinux", "rg28xx.conf"), "conf rg28xx")
        self.assertEqual(self.card_file("extlinux", "ddr3", "rg35xx-sp.conf"), "conf ddr3 rg35xx-sp")
        self.assertEqual(self.card_file("dtbs", "ddr3", "a.dtb"), "dtb ddr3")

    def test_a_card_from_before_model_txt_gets_the_releases(self):
        write(os.path.join(self.card, "extlinux", "extlinux.conf"), "old conf")
        self.release(model_txt="model=rg40xx-h\n")
        self.install()
        self.assertEqual(self.card_file("model.txt"), "model=rg40xx-h\n")
        self.assertEqual(self.card_file("extlinux", "extlinux.conf"), "conf rg40xx-h")

    def test_model_txt_is_read_as_uboot_reads_it(self):
        write(os.path.join(self.card, "model.txt"), "#  rg28xx\r\n  model=rg28xx\r\nmodel=rg35xx-sp\r\n")
        self.release()
        self.install()
        self.assertEqual(self.card_file("extlinux", "extlinux.conf"), "conf rg28xx")

    def test_an_unknown_model_keeps_the_releases_fallback(self):
        write(os.path.join(self.card, "model.txt"), "model=rg99xx\n")
        self.release()
        self.install()
        self.assertEqual(self.card_file("extlinux", "extlinux.conf"), "conf fallback")

    def test_a_rollback_to_a_release_without_per_model_confs_uses_its_extlinux_conf(self):
        write(os.path.join(self.card, "model.txt"), "model=rg28xx\n")
        self.release(models=False)
        self.install()
        self.assertEqual(self.card_file("model.txt"), "model=rg28xx\n")
        self.assertEqual(self.card_file("extlinux", "extlinux.conf"), "conf fallback")


if __name__ == "__main__":
    unittest.main()
