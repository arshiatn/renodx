# mkrows.py: the four processes' runs. The clean run of an arm stands before its noisy ones: they are held against it.
import pathlib
here = pathlib.Path(__file__).parent / 'rows'; here.mkdir(exist_ok=True)
for w in ('haze', 'black'):
    for how, cells in (('still', ('s30', 's60', 's90', 't60')), ('pan', ('p30', 'p60', 'p90', 'u60'))):
        out = []
        for c in cells:
            big = c[0] in 'sp'; k = ' keep' if c[1:] == '60' else ''
            for a in ('none', 'pass', 'colour', 'swapped'):
                out.append(f'{w} {c} {a} 0 clean{k}')
                if a == 'none': out.append(f'{w} {c} none 1 clean')   # the clean run once more: what Q says of no noise at all
                out += [f'{w} {c} {a} 0{k}', f'{w} {c} {a} 1']
            if big:
                out += [f'{w} {c} shifted 0', f'{w} {c} input 0 clean', f'{w} {c} input 0']
            if c in ('p30', 'p60'): out.append(f'{w} {c} stuck 0')
        (here / f'{w}_{how}.txt').write_text('\n'.join(out) + '\n', newline='\n'); print(w, how, len(out))
