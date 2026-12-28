"""Repeatable camera positions in the dining room and on all four elevations."""
import sys
from pathlib import Path
import json
sample=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(sample),str(sample/'SourceArt/SodaWorks')]
from Views import inspect,cameras,detail_cameras

def envelope():
    return {
        'front':((12.1,-9.55,1.638),(14.196,.0,2.435),42),
        'street':((7.636,-4.307,1.546),(13.26,-.06,2.029),56),
        'letter':((14.62,-3.129,1.692),(13.912,-.21,2.947),48),
        'threshold':((14.875,-2.29,1.547),(14.02,.13,1.39),56),
        'shopwindow':((16.29,-2.758,1.58),(17.313,.096,1.738),48),
        'east':((20.827,1.139,1.587),(19.122,4.503,1.943),60),
        'delivery':((16.88,11.042,1.606),(16.26,7.92,1.584),53),
        'west':((7.948,6.446,1.634),(8.803,3.24,1.715),56),
        'rear':((12.09,14.66,1.564),(13.76,7.96,1.84),53)
    }

def hall():
    return {
        'enter':((14.,.659,1.56),(13.714,5.48,1.44),64),
        'booth':((12.632,2.58,1.51),(10.4,4.15,1.065),47),
        'griddle':((11.494,1.771,1.263),(11.021,1.507,.9),37),
        'records':((10.026,5.004,1.329),(9.325,4.116,1.011),35),
        'breakfast':((11.695,1.323,1.46),(10.355,1.542,1.014),39),
        'wall':((12.374,4.817,1.537),(9.04,4.153,1.977),45),
        'windowseat':((10.853,4.721,1.338),(10.168,4.04,1.155),52),
        'menu':((13.497,4.695,1.612),(12.685,7.73,2.021),55),
        'nightdoor':((15.821,5.536,1.594),(16.16,7.916,1.602),57),
        'floor':((13.096,5.256,.869),(11.392,6.522,.56),44),
        'short':((12.705,3.278,1.308),(11.211,4.097,1.058),35),
        'aisle':cameras()['aisle'],'pass':cameras()['pass'],'bar':cameras()['bar']
    }

if __name__=='__main__':
    import Views
    pack,out,what,*flags=sys.argv[1:]
    Views.cameras={'outside':envelope,'inside':hall}[what]
    inspect(Path(pack).resolve(),Path(out).resolve(),'blue-hour' if 'blue' in flags else 'afternoon',66,'1920x1080')
