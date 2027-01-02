#!/usr/bin/env python3
"""Compile the real RA popup controls in both preview feature configurations."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
source = (ROOT / "3ds_port/src/3ds_bottom_options.inc").read_text(encoding="utf-8")
rows = re.search(r"static const OptRowDef sRowsSystem\[\] = \{(.*?)\n\};", source, re.S).group(1)
assert len(re.findall(r"GAME_ROW\(|EXTRA_ROW\(", rows)) <= 6
assert rows.count('EXTRA_ROW("ra_preview")') == 1
assert 'EXTRA_ROW("ra_vault")' not in rows


def block(start):
    first = source.index("{", start)
    depth = 0
    for i in range(first, len(source)):
        ch = source[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if not depth:
                return source[start:i+1]
    raise AssertionError("unclosed C block")


layout = block(source.index("static void DrawRaPopupButtons("))
activate = block(source.index("if (sOptPopup == OPT_POPUP_RA) {", source.index("static void ActivateOption(")))
keys = block(source.index("if (sOptPopup == OPT_POPUP_RA) {", source.index("static void PopupKeys(")))
fixture = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
typedef unsigned short u16;
typedef struct { int unused; } ViewState;
enum { POP_X=10, POP_W=300, HIT_YES=1, HIT_NO, HIT_CANCEL, HIT_OK };
enum { OPT_POPUP_RA=1, DPAD_LEFT=1, L_BUTTON=2, DPAD_RIGHT=4, R_BUTTON=8,
       A_BUTTON=16, B_BUTTON=32, SELECT_BUTTON=64 };
#define FALSE 0
#define TRUE 1
static int sSlate, sCancelGrey, sRaPage, sOptPopup=OPT_POPUP_RA, sForceRedraw;
static int account, session, vault, page, close_popup, count, last_end;
static const char *action="SIGN OUT", *vault_action="SAVE";
static bool can_session;
static int hits[4];
static const char *labels[4];
static const char *CtrRaDevice_Action(void){return action;}
static bool CtrRaDevice_CanSessionLogin(void){return can_session;}
#ifdef CTR_RA_VAULT
static const char *CtrRaDevice_VaultAction(void){return vault_action;}
static void CtrRaDevice_Vault(void){++vault;}
#endif
static void CtrRaDevice_Account(void){++account;}
static void CtrRaDevice_SessionLogin(void){++session;}
static void RaPage(int dir){page+=dir;}
static void ClosePopup(void){++close_popup;}
static void PopupButton(int x,int w,int col,const char *label,int hit,int marked,const ViewState *s)
{
    (void)col; (void)marked; (void)s;
    assert(count < 4 && x >= POP_X+6 && x+w <= POP_X+POP_W-6);
    assert(!count || x >= last_end+6);
    assert(strlen(label)*6+6 <= (size_t)w);
    for(int i=0;i<count;++i)assert(hits[i]!=hit);
    last_end=x+w; hits[count]=hit; labels[count++]=label;
}
'''
fixture += layout + "\nstatic void ActivateOption(int id) {\n" + activate + "\n}\n"
fixture += "static void PopupKeys(u16 down) {\n" + keys + "\n}\n"
fixture += r'''
static void check(const ViewState *s, size_t total)
{
    count=last_end=0;
    DrawRaPopupButtons(s,total);
    assert(hits[0]==HIT_YES && hits[1]==HIT_NO);
    assert(!strcmp(labels[1],total?"NEXT":can_session?"SIGN IN":"RETRY"));
#ifdef CTR_RA_VAULT
    assert(count==4 && hits[2]==HIT_CANCEL && hits[3]==HIT_OK);
    assert(!strcmp(labels[2],!strcmp(vault_action,"SAVE")?"SAVE TOKEN":vault_action));
#else
    assert(count==3 && hits[2]==HIT_OK);
#endif
}
int main(void)
{
    ViewState s={0};
    check(&s,197);
    action="SIGN IN";can_session=false;check(&s,0);
    action="UNLOCK";can_session=true;vault_action="FORGET";check(&s,0);
    action="WAIT";vault_action="WAIT";check(&s,0);
    PopupKeys(A_BUTTON);assert(account==1 && sRaPage==0);
    PopupKeys(SELECT_BUTTON);
#ifdef CTR_RA_VAULT
    assert(vault==1);
    ActivateOption(HIT_CANCEL);assert(vault==2);
#else
    assert(vault==0);
#endif
    PopupKeys(DPAD_RIGHT);assert(page==1);
    PopupKeys(DPAD_LEFT);assert(page==0);
    ActivateOption(HIT_NO);assert(session==1);
    can_session=false;ActivateOption(HIT_NO);assert(page==1);
    PopupKeys(B_BUTTON);assert(close_popup==1);
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="ra-popup-") as d:
    root = Path(d)
    code = root / "popup.c"
    code.write_text(fixture)
    for vault in (False, True):
        exe = root / ("vault" if vault else "no-vault")
        flags = ["-DCTR_RA_VAULT=1"] if vault else []
        subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror",
                        *flags, str(code), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
print("RA popup: system row limit; three/four distinct fitting buttons; touch, SELECT, paging and close routes passed")
