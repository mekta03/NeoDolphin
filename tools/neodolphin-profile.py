#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Read-only Linux process sampler; no external Python packages."""
import argparse, csv, datetime, os, pathlib, re, subprocess, sys, time, json

PREFIXES = {'dolphin':'org.kde.dolphin-', 'rpm':'local.neodolphin.dolphin-', 'dev':'local.neodolphin.dev.dolphin-'}
HZ = os.sysconf('SC_CLK_TCK')

def discover():
    out = subprocess.check_output(['busctl','--user','--no-pager','--no-legend','--full','list'], text=True)
    found = {}
    for line in out.splitlines():
        fields = line.split()
        if len(fields)<2 or not fields[1].isdigit(): continue
        for label,prefix in PREFIXES.items():
            if re.fullmatch(re.escape(prefix)+r'\d+',fields[0]):
                found.setdefault(label,set()).add(int(fields[1]))
    return found

def snapshot(pid):
    p=pathlib.Path('/proc')/str(pid)
    def stat():
        return (p/'stat').read_text().rsplit(')',1)[1].split()
    a=stat()
    m={}
    for line in (p/'smaps_rollup').read_text().splitlines():
        if ':' in line:
            k,v=line.split(':',1)
            if v.strip().endswith('kB'): m[k]=int(v.split()[0])
    b=stat()
    if a[19]!=b[19]: raise RuntimeError('PID reused')
    return dict(start=int(b[19]), ticks=int(b[11])+int(b[12]), threads=int(b[17]), rss_mib=m['Rss']/1024, pss_mib=m['Pss']/1024, uss_mib=(m['Private_Clean']+m['Private_Dirty'])/1024, fds=len(list((p/'fd').iterdir())))

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--list',action='store_true'); ap.add_argument('--pid',action='append',default=[],metavar='LABEL=PID'); ap.add_argument('--phase',default='idle'); ap.add_argument('--seconds',type=float,default=60); ap.add_argument('--interval',type=float,default=2); ap.add_argument('--output',type=pathlib.Path,default=pathlib.Path('profile.csv'))
    args=ap.parse_args()
    if args.seconds<=0 or args.interval<=0: ap.error('positive seconds and interval required')
    if args.pid:
        targets={}
        for entry in args.pid:
            try: label,pid=entry.split('=',1); pid=int(pid); assert label and pid>0 and label not in targets
            except (ValueError,AssertionError): ap.error('use unique LABEL=PID entries')
            targets[label]=pid
    else:
        found=discover()
        if args.list:
            if not found:
                print('No running Dolphin/NeoDolphin D-Bus instances found. Start the applications or use --pid LABEL=PID.', file=sys.stderr)
                return 1
            for label,pids in found.items(): print(label,*sorted(pids))
            return
        if any(len(v)!=1 for v in found.values()): ap.error('multiple instances; use --pid LABEL=PID')
        targets={k:next(iter(v)) for k,v in found.items()}
    if not targets: ap.error('no running applications found')
    if args.list:
        print(targets); return
    fields=['phase','elapsed_s','label','pid','rss_mib','pss_mib','uss_mib','cpu_pct','threads','fds']
    prev={}; rows=[]; start=time.monotonic()
    meta={'phase':args.phase,'targets':targets,'interval_s':args.interval,'duration_s':args.seconds,'utc':datetime.datetime.now(datetime.timezone.utc).isoformat(),'kernel':os.uname().release,'cpu_count':os.cpu_count()}
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open('x',newline='') as f:
        w=csv.DictWriter(f,fieldnames=fields); w.writeheader()
        print('Sampling',targets,'phase:',args.phase,flush=True)
        try:
            while True:
                for label,pid in targets.items():
                    try: s=snapshot(pid)
                    except (OSError,KeyError,RuntimeError,ValueError) as e: print(label,e,file=sys.stderr); continue
                    now=time.monotonic(); old=prev.get(label)
                    if old and old[1]['start']!=s['start']: raise RuntimeError(f'{label}: PID reused; stop sampling')
                    cpu=None if old is None else 100*(s['ticks']-old[1]['ticks'])/HZ/(now-old[0])
                    prev[label]=(now,s)
                    row=dict(phase=args.phase,elapsed_s=round(now-start,3),label=label,pid=pid,cpu_pct='' if cpu is None else round(cpu,3),**{k:round(s[k],3) for k in ('rss_mib','pss_mib','uss_mib','threads','fds')})
                    w.writerow(row); rows.append(row)
                f.flush()
                remaining=args.seconds-(time.monotonic()-start)
                if remaining<=0: break
                time.sleep(min(remaining,args.interval))
        except KeyboardInterrupt: pass
    meta['samples']=len(rows)
    args.output.with_suffix(args.output.suffix+'.json').write_text(json.dumps(meta,indent=2)+'\n')
    for label in targets:
        r=[x for x in rows if x['label']==label]
        if r: print(f"{label}: {len(r)} samples; PSS first/last/peak: {r[0]['pss_mib']:.1f}/{r[-1]['pss_mib']:.1f}/{max(x['pss_mib'] for x in r):.1f} MiB")
    print('Saved',args.output)
if __name__=='__main__': sys.exit(main())
