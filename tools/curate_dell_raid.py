#!/usr/bin/env python3
"""Extract pinned Dell Intel RST/VMD INF packages without running installers."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import urllib.request
import zipfile

URL='https://downloads.dell.com/FOLDER15124725M/1/WinPE11.0-Drivers-A11-KHF4P.cab'
SHA256='39665d324e4b090f4bcfc7db434b0d9b3924c554694e1bcd7c55675984576830'
SOURCE='https://www.dell.com/support/kbdoc/en-us/000211541/winpe-11-driver-pack'
PACKAGES={
    'rst17':'A_KW2XT_A00-00/WMP/production/Windows11-x64/f6flpy-x64/iaStorAC.inf',
    'rst18':'B_6D2KD_A00-00/WMP/production/Windows11-x64/Drivers/RAID/iaStorAC.inf',
    'vmd19':'C_R6VYH_A00-00/production/Windows11-x64/VMD/iaStorVD.inf',
    'vmd20':'D_108HG_A00-00/Drivers/20/VMD/iaStorVD.inf',
    'vmd21':'D_108HG_A00-00/Drivers/21/VMD/iaStorVD21.inf',
}

def digest(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cab',type=Path,required=True,help='Pinned Dell WinPE 11 A11 CAB; downloaded here if absent')
    parser.add_argument('--extracted',type=Path,required=True,help='Fresh extraction directory, or the existing verified CAB extraction')
    parser.add_argument('--output',type=Path,required=True,help='New curated package directory')
    args=parser.parse_args()
    if not args.cab.exists():
        args.cab.parent.mkdir(parents=True,exist_ok=True)
        with urllib.request.urlopen(URL,timeout=90) as response,args.cab.open('xb') as output:shutil.copyfileobj(response,output)
    if digest(args.cab)!=SHA256:raise ValueError('Dell source CAB SHA-256 differs')
    if not args.extracted.exists():
        args.extracted.mkdir(parents=True)
        subprocess.run(['7z','x','-y',str(args.cab),'-o'+str(args.extracted)],check=True)
    args.output.mkdir(parents=True,exist_ok=False)
    records=[]
    for key,relative in PACKAGES.items():
        inf=args.extracted/'winpe/x64/storage'/relative
        raw=inf.read_bytes();text=raw.decode('utf-16' if raw.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig')
        if not re.search(r'(?im)^\s*Class\s*=\s*SCSIAdapter\s*$',text):raise ValueError('Only storage controller drivers may be curated')
        if re.search(r'(?im)^\s*CopyINF\s*=',text):raise ValueError('Review new CopyINF dependencies before curating storage')
        catalogs=re.findall(r'(?im)^\s*CatalogFile[^=]*=\s*([^\s;]+)',text)
        if not catalogs:raise ValueError('Storage INF has no catalog')
        folder=args.output/'Drivers'/key;folder.mkdir(parents=True)
        for source in inf.parent.iterdir():
            if source.is_symlink() or not source.is_file():raise ValueError('Unexpected storage package layout')
            if source.suffix.lower()=='.inf' and source!=inf:continue
            shutil.copyfile(source,folder/source.name)
        for name in catalogs:
            if not any(p.name.lower()==name.lower() for p in folder.iterdir()):raise ValueError('Storage catalog missing')
        records.append({'inf':str((folder/inf.name).relative_to(args.output)).replace('\\','/'),
            'sourceInf':'winpe/x64/storage/'+relative,
            'driverVersion':re.findall(r'(?im)^\s*DriverVer\s*=\s*(.+)',text)[0].strip(),
            'hardwareIds':sorted(set(re.findall(r'(?i)PCI\\VEN_8086&DEV_[0-9a-f]{4}',text))),
            'catalogs':catalogs})
    shutil.copyfile(args.extracted/'winpe/Readme.txt',args.output/'Dell-Readme.txt')
    files=[{'path':p.relative_to(args.output).as_posix(),'size':p.stat().st_size,'sha256':digest(p)} for p in sorted(args.output.rglob('*')) if p.is_file()]
    manifest={'name':'Dell Intel RST/VMD boot storage','version':'2026.12.10','architecture':'amd64',
        'scope':'Dell client RAID On; Intel RST/VMD only','hardwareTestPassed':False,
        'source':{'url':URL,'sha256':SHA256,'documentation':SOURCE},'infs':records,'files':files}
    (args.output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n',encoding='utf-8')
    (args.output/'README.txt').write_text('Dell Intel RST/VMD boot storage\n\n'
        'Signed OEM storage INF packages for Dell client RAID On support.\n'
        'Service WinPE with the five selected INFs. Do not use ForceUnsigned.\n'
        're-pxe 0.14.6 exports the active Microsoft-trusted Dell Intel controller\n'
        'package from WinPE and adds it to Windows and WinRE before first boot.\n'
        'No BIOS changes or array configuration are performed.\n'
        'No firmware, AMD RAID, PERC or workstation VROC packages are included.\n'
        'Original INF/CAT/SYS files are preserved. Hardware validation is pending.\n'
        'Do not mark this as a model-tested automatic driver-library upload.\n'
        'See manifest.json, Dell-Readme.txt and Dell source documentation.\n',encoding='utf-8')
    archive=args.output.with_suffix('.zip')
    with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED) as z:
        for p in sorted(args.output.rglob('*')):
            if p.is_file():z.write(p,p.relative_to(args.output).as_posix())
    print(json.dumps({'infs':len(records),'files':len(files),'bytes':sum(f['size'] for f in files),'zipSha256':digest(archive)},indent=2))

if __name__=='__main__':main()
