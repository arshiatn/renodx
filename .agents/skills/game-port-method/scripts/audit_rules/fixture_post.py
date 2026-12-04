"""Rule pack of the must-fail fixture's fixture_post (R-235, M14 / M15 of rvg_'s step-1 review): the first post and ui
rules, so the GUARDED kinds of N/A/post and N/A/ui (M14) and the fullscreen / after-ui cross-checks of rule cells (M15)
have cases. Both read the signature only, so a VS without dataflow facts still fires (M14). Fixture shapes, not game
facts: the output semantics of Tales' DrawRectangle VS (B3E3D245, 9AAF56B5), its screen quad 476D537C and its Slate VS
E59850C0."""

SCREEN_OUTPUTS = ({'TEXCOORD0', 'SV_POSITION0'}, {'TEXCOORD0', 'SV_POSITION0', 'TEXCOORD1'})
RULES = {
    'post-screen-vs-b': {
        'axis': 'rt', 'verdict': 'N/A', 'reason': 'post', 'stages': ('vs',),
        'scope': lambda f: f['stage'] == 'vs',
        'needs': {'signature'},
        'predicate': lambda f: not f['position_only'] and set(f['output_semantics']) in SCREEN_OUTPUTS,
        'proof': 'fixture: a VS writing only SV_Position and one or two TEXCOORDs is a screen pass',
        # B3E3D245: the composite, 3 vertices in traces s and t; C81C5E1F: position-only, CAPTURED by its table
        'controls': {'fixture_post': {'positive': ['B3E3D245'], 'negative': ['C81C5E1F']}},
    },
    'ui-slate-vs-b': {
        'axis': 'rt', 'verdict': 'N/A', 'reason': 'ui', 'stages': ('vs',),
        'scope': lambda f: f['stage'] == 'vs',
        'needs': {'signature'},
        'predicate': lambda f: {'COLOR0', 'ORIGINAL_POSITION0'} <= set(f['output_semantics']),
        'proof': 'fixture: a VS writing COLOR0 and ORIGINAL_POSITION0 is a Slate (UI) VS',
        # E59850C0: Slate, every line after the composite in traces s, t and k; C81C5E1F as above
        'controls': {'fixture_post': {'positive': ['E59850C0'], 'negative': ['C81C5E1F']}},
    },
}
