/* Dusk Codec Pack file types: which player opens each type on a double-click.
   Shared by Dusk Tweak, Dusk Player (Options > Formats) and, through Dusk
   Tweak's /assoc command line, the installer.

   Each type has its own ProgID, DuskCodecPack.<ext> (DuskCodecPack.mkv...):
   the type's name, and the chosen player's icon and verbs, copied from the
   player's own media file types (WMVFile, mp3file...) so a .mkv set to
   Windows Media Player looks and opens like a .wmv. Its "DuskPlayer" value
   says which player it is. (0.1.33 used one ProgID per player:
   DuskCodecPack.Media/.WMP/.MP64; those are still recognised.)
   Before a type first points at one of them, what it pointed at is kept in
   HKLM\Software\Dusk\Associations; "the program it had before" and the
   uninstaller put that back. */
#ifndef DUSK_ASSOC_H
#define DUSK_ASSOC_H
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
    ASSOC_OTHER = 0, /* not one of Dusk's: another program or nothing */
    ASSOC_DUSK,
    ASSOC_WMP,
    ASSOC_MP64,
    ASSOC_NPLAYERS,
    ASSOC_RESTORE = 100, /* as a choice: the program it had before Dusk */
    ASSOC_KEEP = 101     /* as a choice: leave it as it is */
};

typedef struct
{
    const char *ext, *desc;
    const char *name; /* the type's name in Explorer ("Matroska video file") */
    int audio;        /* sound only: takes the player's sound file icon */
} AssocType;

extern const AssocType assoc_types[];
extern const unsigned assoc_ntypes;

/* the player's name as shown ("Dusk Player"...) */
const char *assoc_player_name(int player);
/* the player's program; FALSE if it is not on this computer. Dusk Player is
   looked for next to the calling program (Dusk Tweak and Dusk Player share
   a folder) */
BOOL assoc_player_path(int player, char *out, DWORD size);
/* which of Dusk's players type i opens with, or ASSOC_OTHER; name (may be
   NULL) gets a short description of what it opens with */
int assoc_get(unsigned i, char *name, DWORD size);
/* point type i at a player, or ASSOC_RESTORE; ASSOC_KEEP does nothing.
   FALSE if the player is not there. Call assoc_done() after a batch. */
BOOL assoc_set(unsigned i, int player);
void assoc_done(void);
/* every type back to what it had before Dusk; removes Dusk's ProgIDs */
void assoc_restore_all(void);
/* "dusk", "wmp", "mp64", "restore", "keep" -> a choice; -1 if unknown */
int assoc_parse_choice(const char *s);
/* a list of "ext=choice" words (".mkv=wmp all=dusk"): the installer's way in */
int assoc_apply_args(const char *args);

/* The "File types" panel, the same in Dusk Tweak and Dusk Player. The
   dialog must have these controls: */
#define IDC_FT_LIST 1300   /* SysListView32, LVS_REPORT | LVS_SHOWSELALWAYS */
#define IDC_FT_PLAYER 1301 /* COMBOBOX, CBS_DROPDOWNLIST */
#define IDC_FT_SET 1302    /* PUSHBUTTON "Set" */
#define IDC_FT_ALL 1303    /* PUSHBUTTON "Select All" */
void assoc_ui_init(HWND dlg);
/* TRUE if it was one of the panel's commands */
BOOL assoc_ui_command(HWND dlg, WORD id);
/* write the choices made in the panel; TRUE if anything changed */
BOOL assoc_ui_apply(HWND dlg);
/* the panel's choices made but not written yet */
BOOL assoc_ui_pending(void);

#ifdef __cplusplus
}
#endif
#endif
