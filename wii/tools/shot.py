"""Turns a shotN_WxH.yuv from the Wii into a PNG: shot.py <file> <out.png>"""
import re, sys
from PIL import Image
w, h = map(int, re.search(r"_(\d+)x(\d+)\.yuv$", sys.argv[1]).groups())
d = open(sys.argv[1], "rb").read()
y = Image.frombytes("L", (w, h), d[0::2])
c = [Image.frombytes("L", (w // 2, h), d[i::4]).resize((w, h)) for i in (1, 3)]
Image.merge("YCbCr", (y, *c)).convert("RGB").resize((h * 16 // 9, h)).save(sys.argv[2])
