#!/usr/bin/python3
"""Sends one 65-byte feature report to the virtual Steam Deck controller's hidraw node and prints how many bytes the
kernel says were sent. SDL's Steam Deck driver needs all 65 (InputPlumber patch 0006); stock InputPlumber answered 0.
The report is ID_CLEAR_DIGITAL_MAPPINGS (0x81), which SDL itself sends when it opens the controller.
  deck-feature-report.py [tries]      (root, on the device)"""
import fcntl
import glob
import os
import sys


def ioc(direction, nr, size):
    return (direction << 30) | (size << 16) | (ord("H") << 8) | nr


def controller_node():
    for dev in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        hid = os.path.realpath(os.path.join(dev, "device"))
        interface = os.path.basename(os.path.dirname(hid))
        if ":28DE:1205." in os.path.basename(hid).upper() and interface.endswith(".2"):
            return "/dev/" + os.path.basename(dev)
    return None


node = controller_node()
if not node:
    sys.exit("no Steam Deck controller interface 2 hidraw node")
report = bytearray(65)
report[1] = 0x81
for i in range(int(sys.argv[1]) if len(sys.argv) > 1 else 5):
    fd = os.open(node, os.O_RDWR)
    try:
        buf = bytearray(report)
        sent = fcntl.ioctl(fd, ioc(3, 0x06, len(buf)), buf, True)
        print("%s: HIDIOCSFEATURE(65) returned %d" % (node, sent))
    finally:
        os.close(fd)
