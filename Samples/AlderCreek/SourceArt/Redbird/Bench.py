"""Pair uncapped measurements of the same restaurant camera route without readback."""
from pathlib import Path
import sys,statistics
from Angles import hall,envelope
from Timings import check,write_json

def route():
    rooms=hall()
    yard=envelope()
    return {**{k:rooms[k] for k in ('enter','booth','records','griddle','menu','pass','bar')},
            **{k:yard[k] for k in ('threshold','street','rear')}}

if __name__=='__main__':
    import Timings
    previous,current,destination=sys.argv[1:4]
    out=Path(destination).resolve()
    out.mkdir(exist_ok=False,parents=True)
    Timings.cameras=route
    check(Path(previous).resolve(strict=True),Path(current).resolve(strict=True),out,78)
