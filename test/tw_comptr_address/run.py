"""No `&` on a WRL ComPtr whose pointer is still wanted.

ComPtr's own & lets go of what it holds and sets it to null [Microsoft: WRL ComPtr::operator&, client.h ComPtrRef]. As an
output (Create*, Get*, As) that is right. Handed to a D3D call that takes the pointer as an input, or to a helper of ours
that reads it before it writes it (grown, kept or copied in place), it is a null pointer: a crash, or a thing made anew at
every call. There std::addressof is the form (GetAddressOf for the D3D call).

A text check, no build: every helper with a ComPtr<T>* parameter is looked up, and whether it wants what the pointer holds: its
first use is a read (`!*p`, `*p ||`, `(*p)->`, `p->Get()`), or it can end well before it writes (`return true;`, `return;`,
`return S_OK;`: what was there stays, but the & has let it go). Then every call that hands it `&x`. A helper is taken from the
caller's own file (the nearest before the call), else from all files when those that have the parameter at that place agree.
And `c ? &x : nullptr`: its type is ComPtrRef, whose null arm is written through [client.h, ComPtrRef::operator T*].
What it can't see: a pointer handed on through a second helper, a helper that is a macro or a template parameter, a list of
addresses (`{&a, &b}`: right only where all are made anew). Not decided, printed with --list: a member whose name is a raw
pointer elsewhere in the same folder, or declared in another folder and handed to another file's helper.

CONTROLS first: planted faults that must be caught, right uses that must not. Usage:
python -I run.py [--commit SHA] [--list]   (without --commit: the files as they lie in this tree)
"""
import argparse
import bisect
import collections
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENDINGS = (".hpp", ".h", ".cpp")
# The old form on purpose.
ALLOWED = {"test/tw_kept_buffers/tests.cpp": "times the old form beside today's"}
# D3D calls that take pointers as an input, and the argument that holds them (from 0).
D3D_INPUTS = {**{stage + "Set" + kind: 2 for stage in ("VS", "HS", "DS", "GS", "PS", "CS")
                 for kind in ("ShaderResources", "ConstantBuffers", "ConstantBuffers1", "Samplers", "UnorderedAccessViews")},
              "IASetVertexBuffers": 2, "SOSetTargets": 1, "OMSetRenderTargets": 1, "OMSetRenderTargetsAndUnorderedAccessViews": (1, 5),
              "SetDescriptorHeaps": 1, "ExecuteCommandLists": 1, "MakeResident": 1, "Evict": 1, "EnqueueMakeResident": 2,
              "SetResidencyPriority": 1, "AcquireWrappedResources": 0, "ReleaseWrappedResources": 0}
HIDDEN = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.S)
PARAMETER = re.compile(r"(?<!<)\b(?:Microsoft::WRL::)?ComPtr<[\w:]+>\s*\*\s*(?:const\s+)?(\w+)\s*(?=[,)=])")
LAMBDA = re.compile(r"\[[^\[\]]*\]\s*(?:\([^()]*\)\s*)?(?:mutable\s*)?(?:->[^{;]*)?\{")
ENDS_WELL = re.compile(r"\breturn(?: true| S_OK)?;")
OTHER_TYPE = r"(?:^|[;{(,]) ?(?:static |const |constexpr )*(?!return\b|else\b|case\b)[A-Za-z_][\w:]*(?:<[^;(){}]*>)? ?&? ?%s ?(?:=|;|\{)"
OR_NULL = re.compile(r"\? ?&([A-Za-z_]\w*(?:(?:\.|->)\w+|\[[^\[\]\n]*\])*) ?: ?nullptr|\? ?nullptr ?: ?&([A-Za-z_]\w*(?:(?:\.|->)\w+|\[[^\[\]\n]*\])*)")
PLACE = re.compile(r"(?<=[(,?: ])&([A-Za-z_]\w*(?:(?:::|\.|->)\w+|\[[^\[\]\n]*\]|\(\))*)(?= ?[,)}\n])")


def Closing(text, at, opened, closed):
    depth = 0
    for i in range(at, len(text)):
        if text[i] == opened:
            depth += 1
        elif text[i] == closed:
            depth -= 1
            if depth == 0:
                return i
    return -1


def CallAt(text, at):
    """The call around a place: its name, the place's argument number, the bracket's position."""
    depth = commas = 0
    for i in range(at - 1, max(-1, at - 6000), -1):
        c = text[i]
        if c in ")]}":
            depth += 1
        elif c in "([{":
            if depth == 0:
                if c != "(":
                    return "", 0, i
                name = re.search(r"(\w+)\s*(?:<[^<>;]*>\s*)?$", text[max(0, i - 200):i])
                return (name.group(1) if name else ""), commas, i
            depth -= 1
        elif c == "," and depth == 0:
            commas += 1
        elif c == ";" and depth == 0:
            return "", 0, i
    return "", 0, 0


def ReadsFirst(body, name):
    """Whether a helper's body wants what the pointer holds: reads it first, or can end well before it writes. None: no use that says it."""
    lambdas = [(m.end() - 1, Closing(body, m.end() - 1, "{", "}")) for m in LAMBDA.finditer(body)]
    for use in re.finditer(r"\b" + name + r"\b", body):
        if any(first < use.start() < last for first, last in lambdas):
            continue
        # Ended well before its first write, it leaves what was there: wanted. (One that only hands the pointer on says nothing.)
        kept = any(not any(first < end.start() < last for first, last in lambdas) for end in ENDS_WELL.finditer(body, 0, use.start()))
        before, after = body[max(0, use.start() - 3):use.start()], body[use.end():use.end() + 40]
        if re.match(r"->(?:ReleaseAndGetAddressOf|GetAddressOf|Reset|Attach)\(", after):
            return kept
        if before.endswith("*"):
            return kept or not re.match(r"\s*=[^=]", after)
        if re.match(r"->Get\(\)|->", after):
            return True
    return None


class Tree:
    def __init__(self, texts):
        self.texts = {path: re.sub(r"[ \t]+", " ", HIDDEN.sub(lambda m: re.sub(r"[^\n]", "", m.group(0)) or " ", text)) for path, text in texts.items()}
        self.lines = {path: [m.start() for m in re.finditer("\n", text)] for path, text in self.texts.items()}
        self.helpers = collections.defaultdict(list)  # name -> (path, place, argument, reads first)
        self.kinds = collections.defaultdict(lambda: collections.defaultdict(set))  # folder -> name -> "com" / "raw"
        for path, text in self.texts.items():
            if "ComPtr" in text:
                self.Declarations(path, text)

    @staticmethod
    def Folder(path):
        return "/".join(path.split("/")[:3 if path.startswith("src/games/") else 2])

    def Declarations(self, path, text):
        for match in PARAMETER.finditer(text):
            _, argument, bracket = CallAt(text, match.start())
            close = Closing(text, bracket, "(", ")")
            head = text[max(0, bracket - 200):bracket]
            name = re.search(r"(\w+)\s*=\s*\[[^\[\]]*\]\s*$", head) or re.search(r"(\w+)\s*$", head)
            start = re.compile(r"\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->\s*[\w:<>*& ]+)?\s*\{").match(text, close) if close > 0 else None
            if name and start:
                reads = ReadsFirst(text[start.end():Closing(text, start.end() - 1, "{", "}")], match.group(1))
                if reads is not None:
                    self.helpers[name.group(1)].append((path, match.start(), argument, reads))
        kinds = self.kinds[self.Folder(path)]
        for match in re.finditer(r"\bComPtr<[^;(){}]*?>\s*&?\s*((?:\w+\s*(?:\[[^\]]*\])*\s*,\s*)*\w+)\s*(?:\[[^\]]*\])*\s*[;={),:]", text):
            for name in re.findall(r"\w+(?=\s*(?:\[|,|$))", match.group(1)):
                kinds[name].add("com")
        for match in re.finditer(r"\b(?:array|vector)<\s*(?:Microsoft::WRL::)?ComPtr<[^;(){}]*?>[^;(){}]*?>\s*&?\s*(\w+)\s*[;={),]", text):
            kinds[match.group(1)].add("com")
        for match in re.finditer(r"\b(?:ID3D\w+|IDXGI\w+|IUnknown|auto)\s*\*\s*(?:const\s+)?(\w+)\s*[;=,)\]]", text):
            kinds[match.group(1)].add("raw")

    def Kind(self, path, at, name):
        """com / raw / both / none: a plain name's nearest declaration before it, a member's name in the folder."""
        whole = name
        name = re.findall(r"\w+", re.sub(r"\[[^\]]*\]|\(\)", "", name))[-1]
        text = self.texts[path]
        if re.fullmatch(r"\w+(?:\[[^\]]*\])*", whole):
            found = None
            for match in re.finditer(r"[\w>\]*&,\[] ?[&*]* ?\b" + name + r"(?= ?[;=,){\[:\]])", text[max(0, at - 60000):at]):
                line = match.string[match.string.rfind("\n", 0, match.start()) + 1:match.end()]
                if re.search(r"auto ?&{1,2} ?\[[^\]]*\b" + name + "$", line):
                    # A const reference's & does not compile into a pointer that could be written.
                    found = "raw" if re.search(r"const auto ?&", line) else "both"
                elif re.search(r"\bComPtr<[^;=(){}]*>[^;(){}=]*\b" + name + "$", line):
                    listed = re.search(r"\b(?:array|vector|deque|span)<[^;=(){}]*ComPtr<", line) is not None
                    found = "com" if whole.endswith("]") or not listed else "none"
                elif re.search(r"[\w>] ?\*{1,2} ?(?:const )?" + name + "$", line):
                    found = "raw"
            if found:
                return found
        kinds = self.kinds[self.Folder(path)].get(name, set())
        return "both" if len(kinds) == 2 else next(iter(kinds), "none")

    def Helper(self, path, at, name, argument):
        """True / False: reads first / writes first. None: no such helper, or two that differ."""
        same = [row for row in self.helpers.get(name, ()) if row[2] == argument]
        own = [row for row in same if row[0] == path]
        if own:
            before = [row for row in own if row[1] < at]
            return (before or own)[-1][3]
        if not same:
            return None
        if re.search(r"\b(?:auto|bool|void|HRESULT) " + name + r" ?(?:= ?\[|\([^()]*\) ?\{)", self.texts[path]):
            return None  # the caller's file has its own of that name, without a ComPtr* there
        return same[0][3] if len({row[3] for row in same}) == 1 else None

    def Check(self):
        faults, unsure = [], []
        for path, text in self.texts.items():
            if path in ALLOWED:
                continue
            for match in PLACE.finditer(text):
                before = text[max(0, match.start() - 40):match.start()].rstrip()
                if not before or before[-1] not in "(,?:":
                    continue
                name, argument, _ = CallAt(text, match.start())
                if not name:
                    continue
                inputs = D3D_INPUTS.get(name, ())
                input_call = argument in (inputs if isinstance(inputs, tuple) else (inputs,))
                if not input_call and not self.Helper(path, match.start(), name, argument):
                    continue
                kind = self.Kind(path, match.start(), match.group(1))
                row = "%s:%d: %s(.. &%s ..)" % (path, bisect.bisect_left(self.lines[path], match.start()) + 1, name, match.group(1))
                # Only a ComPtr's & becomes a ComPtr<T>*: with the helper in this file its name needs no more.
                own = any(helper[0] == path and helper[2] == argument for helper in self.helpers.get(name, ()))
                if kind == "com" or (not input_call and (kind == "both" or (kind == "none" and own))):
                    faults.append(row)
                elif kind == "both" or (kind == "none" and not input_call):
                    unsure.append(row)
            for match in OR_NULL.finditer(text):
                name = match.group(1) or match.group(2)
                kind = self.Kind(path, match.start(), name)
                plain = re.match(r"\w+", name).group(0)
                if re.fullmatch(r"\w+(?:\[[^\]]*\])*", name):
                    declared = [m.group(0) for m in re.finditer(OTHER_TYPE % plain, text[max(0, match.start() - 60000):match.start()], re.M)]
                    if declared and "ComPtr<" not in declared[-1] and "auto" not in declared[-1]:
                        continue
                elif name.endswith(("->first", "->second", ".first", ".second")):
                    kind = "both"
                if kind in ("com", "both"):
                    row = "%s:%d: &%s or nullptr" % (path, bisect.bisect_left(self.lines[path], match.start()) + 1, name)
                    (faults if kind == "com" else unsure).append(row)
        return faults, unsure


HELPERS = """
inline void Keep(ID3D11Device* device, ComPtr<ID3D11Buffer>* kept) { if (*kept) return; device->CreateBuffer(&DESC, nullptr, kept->GetAddressOf()); }
inline bool Make(ID3D11Device* device, ComPtr<ID3D11Buffer>* made) { return SUCCEEDED(device->CreateBuffer(&DESC, nullptr, made->GetAddressOf())); }
struct Objects { ComPtr<ID3D11Buffer> settings; std::array<ComPtr<ID3D11Buffer>, 4> streams; };
inline bool ViewOf(ID3D11Texture2D* texture, ID3D11Texture2D* last, ComPtr<ID3D11ShaderResourceView>* view) { if (texture == last) return true;
 return SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, view->ReleaseAndGetAddressOf())); }
inline bool Fill(ID3D11Device* device, ComPtr<ID3D11Buffer>* made) { if (device == nullptr) return false; return SUCCEEDED(device->CreateBuffer(&DESC, nullptr, made->GetAddressOf())); }
"""
CONTROLS = [  # (caught?, what, text)
    (True, "a kept buffer handed to a helper that reads it", "void F() { Keep(device, &objects.settings); }"),
    (True, "keep_bytes, Divinity's crash of 12-25", "void F() { const auto keep_bytes = [&](ComPtr<ID3D11Buffer>* buffer, UINT* offset) { D3D11_BUFFER_DESC desc = {};\n"
                                                    " (*buffer)->GetDesc(&desc); return true; };\n room = room && keep_bytes(&record.streams[stream], &record.offsets[stream]); }"),
    (True, "a view bound with &", "void F() { ComPtr<ID3D11ShaderResourceView> view; context->PSSetShaderResources(0, 1, &view); }"),
    (True, "a heap bound with &", "void F() { ComPtr<ID3D12DescriptorHeap> heap; list->SetDescriptorHeaps(1, &heap); }"),
    (True, "a view kept while its texture stays (Warhammer III)", "void F() { ViewOf(flags, last, &objects.flags_view); }\nstruct O { ComPtr<ID3D11ShaderResourceView> flags_view; };"),
    (True, "a member of another folder's struct, the helper here", "void F() { Keep(device, &elsewhere.unknown_member); }"),
    (True, "a ComPtr's address or null", "void F() { Other(passes ? &objects.settings : nullptr); }"),
    (False, "another's address or null", "void F() { D3D11_SUBRESOURCE_DATA init; device->CreateBuffer(&DESC, data ? &init : nullptr, objects.settings.GetAddressOf()); }"),
    (False, "a description of a member's name, or null", "void F() { const D3D11_SUBRESOURCE_DATA settings = {.pSysMem = data}; device->CreateBuffer(&DESC, data ? &settings : nullptr, &made); }"),
    (False, "a helper that hands the pointer on, nothing to build", "bool Built(int count, ComPtr<ID3D11Buffer>* made) { if (count == 0) return true; return Build(count, made); }\nvoid F() { Built(count, &objects.settings); }"),
    (False, "a helper that ends early only when it fails", "void F() { Fill(device, &objects.settings); }"),
    (False, "std::addressof", "void F() { Keep(device, std::addressof(objects.settings)); }"),
    (False, "a helper that only writes", "void F() { Make(device, &objects.settings); }"),
    (False, "a raw pointer bound with &", "void F() { ID3D11ShaderResourceView* view = nullptr; context->PSSetShaderResources(0, 1, &view); }"),
    (False, "GetAddressOf", "void F() { ComPtr<ID3D11ShaderResourceView> view; context->PSSetShaderResources(0, 1, view.GetAddressOf()); }"),
]


def Git(*arguments, given=None):
    return subprocess.run(["git", "-C", str(ROOT), *arguments], input=given, capture_output=True, check=True).stdout


def ReadTree(commit):
    if commit is None:
        paths = [p for p in Git("ls-files", "--", "src", "test").decode().splitlines() if p.endswith(ENDINGS)]
        return {p: (ROOT / p).read_text(encoding="utf-8", errors="replace") for p in paths if (ROOT / p).is_file()}
    paths = [p for p in Git("ls-tree", "-r", "--name-only", commit, "--", "src", "test").decode().splitlines() if p.endswith(ENDINGS)]
    data = Git("cat-file", "--batch", given="".join(f"{commit}:{p}\n" for p in paths).encode())
    texts, at = {}, 0
    for path in paths:
        end = data.index(b"\n", at)
        size = int(data[at:end].split()[2])
        texts[path] = data[end + 1:end + 1 + size].decode("utf-8", "replace").replace("\r\n", "\n")
        at = end + size + 2
    return texts


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--commit")
    parser.add_argument("--list", action="store_true", help="also the places not decided")
    options = parser.parse_args()
    good = True
    for caught, what, text in CONTROLS:
        found = bool(Tree({"src/games/control/a.hpp": HELPERS + text}).Check()[0])
        good = good and found == caught
        print("%s control: %s: %s" % ("PASS" if found == caught else "FAIL", what, "caught" if found else "not caught"))
    texts = ReadTree(options.commit)
    tree = Tree({path: text for path, text in texts.items() if "ComPtr" in text})
    faults, unsure = tree.Check()
    readers = sum(row[3] for rows in tree.helpers.values() for row in rows)
    # A tree in which no helper is seen to read its pointer was not read.
    seen = readers >= 5
    print("%s %d files, %d ComPtr* parameters, %d of them read first" % ("PASS" if seen else "FAIL", len(tree.texts), sum(map(len, tree.helpers.values())), readers))
    for row in faults:
        print("FAIL", row)
    if options.list:
        for row in unsure:
            print("not decided", row)
    good = good and seen and not faults
    print("%s ComPtr addresses: %d faults, %d places not decided" % ("PASS" if good else "FAIL", len(faults), len(unsure)))
    sys.exit(0 if good else 1)


main()
