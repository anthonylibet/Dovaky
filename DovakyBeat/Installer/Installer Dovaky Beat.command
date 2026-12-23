#!/bin/bash
# Installe Dovaky Beat sur macOS : plugins VST3 + AU (Dovaky Beat, Dovaky Sampler et Dovaky FX), et script Ableton (création des pistes).
# Double-clic dans le Finder, ou dans le Terminal : bash "Installer Dovaky Beat.command"
# Option : bash "Installer Dovaky Beat.command" "/chemin/vers/User Library"

set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
VST3_SRC="$HERE/Dovaky Beat.vst3"
AU_SRC="$HERE/Dovaky Beat.component"
SAMPLER_VST3_SRC="$HERE/Dovaky Sampler.vst3"
SAMPLER_AU_SRC="$HERE/Dovaky Sampler.component"
FX_VST3_SRC="$HERE/Dovaky FX.vst3"
FX_AU_SRC="$HERE/Dovaky FX.component"
SCRIPT_SRC="$HERE/Script Ableton/DovakyBeat"

VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"

echo ""
echo "=== Installation de Dovaky Beat ==="
echo ""

fail() { echo ""; echo "ERREUR : $1"; echo ""; read -r -p "Appuie sur Entrée pour fermer." _ ; exit 1; }

[ -d "$VST3_SRC" ] || fail "« Dovaky Beat.vst3 » introuvable à côté de ce script. Décompresse tout le zip avant de lancer l'installation."
[ -f "$SCRIPT_SRC/__init__.py" ] || fail "Le dossier « Script Ableton/DovakyBeat » est introuvable à côté de ce script."

# --- Dossier User Library d'Ableton -------------------------------------------------
decode_xml() { sed -e 's/&quot;/"/g' -e "s/&apos;/'/g" -e 's/&lt;/</g' -e 's/&gt;/>/g' -e 's/&amp;/\&/g'; }

find_user_library() {
    if [ -n "${1:-}" ]; then echo "$1"; return; fi
    # Live enregistre l'emplacement de la User Library dans Library.cfg (version la plus récente d'abord)
    while IFS= read -r cfg; do
        [ -f "$cfg" ] || continue
        block="$(sed -n '/<UserLibrary>/,/<\/UserLibrary>/p' "$cfg")"
        path="$(printf '%s\n' "$block" | sed -n 's/.*<ProjectPath Value="\([^"]*\)".*/\1/p' | head -n 1 | decode_xml)"
        name="$(printf '%s\n' "$block" | sed -n 's/.*<ProjectName Value="\([^"]*\)".*/\1/p' | head -n 1 | decode_xml)"
        path="${path%/}"
        if [ -n "$path" ] && [ -n "$name" ] && [ -d "$path/$name" ]; then echo "$path/$name"; return; fi
        if [ -n "$path" ] && [ -d "$path" ] && [ "$(basename "$path")" = "User Library" ]; then echo "$path"; return; fi
    done < <(ls -td "$HOME/Library/Preferences/Ableton"/Live*/Library.cfg 2>/dev/null)
    echo "$HOME/Music/Ableton/User Library"
}

USER_LIBRARY="$(find_user_library "${1:-}")"
REMOTE_DIR="$USER_LIBRARY/Remote Scripts"

# --- Plugin ---------------------------------------------------------------------------
install_bundle() {   # $1 = source, $2 = dossier de destination
    local dest="$2/$(basename "$1")"
    mkdir -p "$2" || fail "Impossible de créer $2"
    rm -rf "$dest"
    cp -R "$1" "$2/" || fail "Impossible de copier $(basename "$1") dans $2"
    # Le plugin n'est pas notarisé par Apple : on retire la quarantaine et on le re-signe localement.
    command -v xattr >/dev/null && xattr -cr "$dest" 2>/dev/null
    chmod -R u+rwX "$dest"
    [ -d "$dest/Contents/MacOS" ] && chmod +x "$dest/Contents/MacOS/"* 2>/dev/null
    command -v codesign >/dev/null && codesign --force --deep -s - "$dest" >/dev/null 2>&1
    echo "  ✓ $(basename "$1")  →  $2"
}

echo "Plugins :"
install_bundle "$VST3_SRC" "$VST3_DIR"
[ -d "$SAMPLER_VST3_SRC" ] && install_bundle "$SAMPLER_VST3_SRC" "$VST3_DIR"
[ -d "$FX_VST3_SRC" ] && install_bundle "$FX_VST3_SRC" "$VST3_DIR"
if [ -d "$AU_SRC" ] || [ -d "$SAMPLER_AU_SRC" ] || [ -d "$FX_AU_SRC" ]; then
    [ -d "$AU_SRC" ] && install_bundle "$AU_SRC" "$AU_DIR"
    [ -d "$SAMPLER_AU_SRC" ] && install_bundle "$SAMPLER_AU_SRC" "$AU_DIR"
    [ -d "$FX_AU_SRC" ] && install_bundle "$FX_AU_SRC" "$AU_DIR"
    # Force macOS à relire la liste des plugins AU
    killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
fi

# --- Script Ableton --------------------------------------------------------------------
echo ""
echo "Script Ableton :"
mkdir -p "$REMOTE_DIR" || fail "Impossible de créer $REMOTE_DIR"
rm -rf "$REMOTE_DIR/DovakyBeat"
cp -R "$SCRIPT_SRC" "$REMOTE_DIR/DovakyBeat" || fail "Impossible de copier le script dans $REMOTE_DIR"
find "$REMOTE_DIR/DovakyBeat" -name "__pycache__" -type d -prune -exec rm -rf {} + 2>/dev/null
command -v xattr >/dev/null && xattr -cr "$REMOTE_DIR/DovakyBeat" 2>/dev/null
echo "  ✓ DovakyBeat  →  $REMOTE_DIR"

# --- Fin ---------------------------------------------------------------------------------
echo ""
if pgrep -x "Live" >/dev/null 2>&1; then
    echo "⚠️  Ableton Live est ouvert : quitte-le et relance-le."
    echo ""
fi
cat <<'TXT'
Installation terminée. Dans Ableton Live :
  1. Réglages → Plug-ins : active « Utiliser les dossiers système VST3 » (et Audio Units),
     puis clique « Rescanner ». Dovaky Beat, Dovaky Sampler et Dovaky FX apparaissent dans Plug-ins → Dovaky.
  2. Réglages → Link, Tempo & MIDI : dans une case « Control Surface » libre, choisis
     « DovakyBeat » (Entrée et Sortie : Aucun).
  3. Mets Dovaky Beat sur une piste MIDI, ouvre « Bibliothèque » pour vérifier que ton
     dossier Splice est trouvé, et c'est parti.

TXT
read -r -p "Appuie sur Entrée pour fermer." _
exit 0
