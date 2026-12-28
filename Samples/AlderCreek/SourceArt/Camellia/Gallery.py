"""Use the same review controls for consecutive wardrobe releases."""
from pathlib import Path
import sys

def save(work):
    template=Path(__file__).resolve().parent.parent/'Briar/Review.html'
    text=template.read_text(encoding='utf8').replace('R20','R21').replace('R19','R20')
    text=text.replace('Nora　·　Redbird','Nora　·　Camellia').replace('Redbird 餐馆','Redbird · 山茶花')
    text=text.replace("../screens/reference-final/","../../r20/screens/static-final/")
    text=text.replace("old?'../../r19/screens/delivered'+(blue?'-blue':''):'../screens/'+(blue?'blue':'final')",
        "(old?'../../r20/':'../')+'screens/'+(blue?'blue':'final')")
    text=text.replace("'../screens/'+(old?(blue?'baseline-blue':'baseline'):(blue?'blue-angles':'final-angles'))",
        "(old?'../../r20/':'../')+'screens/'+(blue?'blue-angles':'final-angles')")
    text=text.replace('两版使用相同棚灯和机位，手臂和脚的位置有所调整。','两版使用同一套灯光、镜头和静态站姿。')
    if 'r19/' in text or 'reference-final' in text or 'baseline-blue' in text:
        raise ValueError('Previous review layout changed')
    (work/'checked/index.html').write_text(text,encoding='utf8')

if __name__=='__main__':save(Path(sys.argv[1]))
