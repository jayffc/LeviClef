#!/usr/bin/env python3
"""Verify the recorded furnace ABI against an owned, local arm64 game library.

No game binary is downloaded, modified or included in this repository.
"""
import argparse
import hashlib
import json
import mmap
from pathlib import Path
import re
import struct
ROOT=Path(__file__).resolve().parents[1]
def verify(path):
 evidence=json.loads((ROOT/'docs/abi/furnace-arm64.json').read_text())
 with path.open('rb') as source, mmap.mmap(source.fileno(),0,access=mmap.ACCESS_READ) as data:
  if data[:6]!=b'\x7fELF\x02\x01' or struct.unpack_from('<H',data,18)[0]!=183:raise ValueError('Expected little-endian ELF64/AArch64')
  digest=hashlib.sha256(data).hexdigest()
  if digest!=evidence['binary_sha256']:raise ValueError('This binary does not match the recorded ABI evidence')
  phoff,shoff=struct.unpack_from('<QQ',data,32);phsize,phcount,shsize,shcount=struct.unpack_from('<HHHH',data,54)
  segments=[struct.unpack_from('<IIQQQQQQ',data,phoff+i*phsize) for i in range(phcount)]
  def offset(address):
   for kind,flags,fileoff,va,_,size,_,_ in segments:
    if kind==1 and va<=address<va+size:return address-va+fileoff
   raise ValueError(f'Address outside file-backed load segments: {address:x}')
  relocs={}
  for i in range(shcount):
   header=struct.unpack_from('<IIQQQQIIQQ',data,shoff+i*shsize)
   if header[1]!=4:continue
   start,size=header[4:6]
   for target,info,addend in struct.iter_unpack('<QQq',data[start:start+size]):
    if info&0xffffffff==1027:relocs[target]=addend
  def pointer(address):return relocs.get(address,struct.unpack_from('<Q',data,offset(address))[0])
  vt=int(evidence['primary_vtable'],16);ti=int(evidence['typeinfo'],16);tick=int(evidence['tick'],16)
  if pointer(vt-16)!=0 or pointer(vt-8)!=ti:raise ValueError('Recorded primary vtable/typeinfo mismatch')
  name=pointer(ti+8);start=offset(name);end=data.find(b'\0',start)
  if data[start:end]!=b'23FurnaceScreenController':raise ValueError('RTTI class name mismatch')
  if pointer(vt+int(evidence['tick_slot'],16))!=tick:raise ValueError('Furnace tick virtual slot mismatch')
  pattern=evidence['signature'].split();regex=b''.join(b'.' if x=='?' else re.escape(bytes.fromhex(x)) for x in pattern)
  hits=[m.start() for m in re.finditer(regex,data,re.S)]
  if hits!=[offset(tick)]:raise ValueError('Furnace tick signature is not unique at the recorded entry')
 return {'binary_sha256':digest,'class':'FurnaceScreenController','primary_vtable_verified':True,'unique_tick_signature_verified':True,'game_runtime_test':False}
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('library',type=Path);a=p.parse_args()
 print(json.dumps(verify(a.library),indent=2))
if __name__=='__main__':main()
