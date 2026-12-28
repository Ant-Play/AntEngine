"""Audit the actual nape, panel and complexion resources in a normal R21 export."""
from pathlib import Path
import json,sys
sys.path.insert(0,str(Path(__file__).resolve().parent.parent/'Briar'))
from Audit import compare,stage

if __name__=='__main__':
    root=Path(sys.argv[1]).resolve()
    compare(root,expected_masks=('Nora caramel','Nora gossamer'))
    checks=json.loads((root/'checked/identity.json').read_bytes())
    assert {'Nora lake','Nora porcelain','Nora chestnut','Nora roast','Nora cocoa',
            'Nora gossamer','Nora caramel'}<=checks['materialOcclusion'].keys()
    assert 'alder-creek.people.nora.camellia' in json.loads((root/'built/Nora.json').read_bytes())['parts']
    for path in sys.argv[2:]:
        stage(root,Path(path).resolve(),reference='R20',compiled_shader=root/'checked/verified.ashlib')
