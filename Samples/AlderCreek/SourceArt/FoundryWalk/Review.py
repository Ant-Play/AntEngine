"""Run the same R25 day or blue-hour inspection route against any staged build."""
from pathlib import Path
import argparse
import json
import sys
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parents[1]))
from SourceArt.Promenade import Capture

EXTRA=json.loads((HERE/'Routes.json').read_bytes())
DETAILS=json.loads((HERE/'Details.json').read_bytes())
Capture.cameras.update(EXTRA)
Capture.cameras.update(DETAILS)
DAY=Capture.DAY+list(EXTRA)
DUSK=Capture.DUSK+list(EXTRA)
shots=Capture.shots

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage',type=Path,required=True)
    p.add_argument('--work',type=Path,required=True)
    p.add_argument('--preset',choices=['afternoon','blue-hour'],default='afternoon')
    p.add_argument('--views',nargs='+',choices=DAY+list(DETAILS))
    p.add_argument('--details',action='store_true',help='Capture the separate close-up route')
    args=p.parse_args()
    views=args.views or (list(DETAILS) if args.details else DAY if args.preset=='afternoon' else DUSK)
    if len(set(views))!=len(views):p.error('Repeated camera name')
    shots(args.stage.resolve(strict=True),args.work.resolve(),views,args.preset)
