#!/bin/sh
# make_installer_pkg.sh
#
# Assembles the FriendSh3ep installer package directory from the built
# binary and project sources. Run this on Linux after a successful
# build (build/AmigaGcc-Release, else build, or BUILD=...).
#
# Usage:
#   ./make_installer_pkg.sh [output_dir]
#
# Default output: ./FriendSh3ep_pkg  (deleted and recreated each run)
#
# The resulting directory can be archived as an LHA for distribution:
#   cd FriendSh3ep_pkg && lha a ../FriendSh3ep1.2.lha *
#

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PKG="${1:-$SCRIPT_DIR/FriendSh3ep_pkg}"

# Directory of the built binary. Override with BUILD=...
if [ -z "$BUILD" ]; then
    BUILD="$SCRIPT_DIR/build/AmigaGcc-Release"
    [ -f "$BUILD/FriendSh3ep" ] || BUILD="$SCRIPT_DIR/build"
fi
INSTALLER_SRC="$SCRIPT_DIR/Installer"
THEMES_SRC="$SCRIPT_DIR/themes"
# webp.datatype package, as assembled by ../WebPDt/make_package.sh
# (cmake --build buildAmiga --target dist). Override with WEBPDT_PKG=...
WEBPDT_PKG="${WEBPDT_PKG:-$SCRIPT_DIR/../WebPDt/buildAmiga/dist/WebPDT}"

# ---------------------------------------------------------------------------
# Sanity checks
# ---------------------------------------------------------------------------
check_file() {
    if [ ! -f "$1" ]; then
        echo "ERROR: required file not found: $1" >&2
        echo "       Is FriendSh3ep built? Looked in $BUILD" >&2
        exit 1
    fi
}

check_file "$BUILD/FriendSh3ep"
check_file "$INSTALLER_SRC/FriendSh3ep.info"
check_file "$SCRIPT_DIR/FriendSh3ep.guide"
check_file "$SCRIPT_DIR/FriendSh3ep.readme"
check_file "$SCRIPT_DIR/LICENSE"
check_file "$INSTALLER_SRC/Install"
check_file "$INSTALLER_SRC/Install.info"
check_file "$INSTALLER_SRC/FriendSh3ep.guide.info"
check_file "$INSTALLER_SRC/FriendSh3ep.readme.info"

if [ ! -d "$THEMES_SRC" ]; then
    echo "ERROR: themes directory not found: $THEMES_SRC" >&2
    exit 1
fi

# Languages: drawers in catalogs/. Same as in Installer/Install, English has no
# catalog.
LANGUAGES="danish dutch french german greek italian norwegian polish portuguese
           russian spanish swedish turkish"
for l in $LANGUAGES; do
    check_file "$SCRIPT_DIR/catalogs/$l/FriendSh3ep.ct"
    grep -q "\"$l\"" "$INSTALLER_SRC/Install" || {
        echo "ERROR: language $l is not in $INSTALLER_SRC/Install" >&2
        exit 1
    }
done

# Up to date catalogs. Stops here if a translation has an error.
echo "Building catalogs..."
python3 "$SCRIPT_DIR/catalogs/mkcatalogs.py" >/dev/null || {
    python3 "$SCRIPT_DIR/catalogs/mkcatalogs.py" | grep -v "same as English" >&2
    exit 1
}

# ---------------------------------------------------------------------------
# (Re)create package directory tree
# ---------------------------------------------------------------------------
echo "Creating package directory: $PKG"
rm -rf "$PKG"
mkdir -p "$PKG/bin"

# ---------------------------------------------------------------------------
# Installer script and icon
# ---------------------------------------------------------------------------
echo "Copying installer..."
# UTF-8 here, but the Amiga needs the accents of LOCALE:Catalogs/ in 8-bit
iconv -f UTF-8 -t ISO-8859-1 "$INSTALLER_SRC/Install" > "$PKG/Install"
cp "$INSTALLER_SRC/Install.info" "$PKG/Install.info"

# ---------------------------------------------------------------------------
# Application binary and icon
# ---------------------------------------------------------------------------
echo "Copying FriendSh3ep binary and icon..."
cp "$BUILD/FriendSh3ep"          "$PKG/bin/FriendSh3ep"
# Not the FriendSh3ep.info of the project root: the program saves its settings
# in the tooltypes of that one when it is run from there.
cp "$INSTALLER_SRC/FriendSh3ep.info" "$PKG/bin/FriendSh3ep.info"

# ---------------------------------------------------------------------------
# Languages. The installer copies the chosen ones to
# LOCALE:Catalogs/<native name>. The drawers have English names here: accents
# don't survive in an LHA made on Linux.
# ---------------------------------------------------------------------------
echo "Copying catalogs..."
for l in $LANGUAGES; do
    mkdir -p "$PKG/catalogs/$l"
    cp "$SCRIPT_DIR/catalogs/$l/FriendSh3ep.catalog" "$PKG/catalogs/$l/"
done

# ---------------------------------------------------------------------------
# Themes (skip Amiga-FS metadata *.uaem sidecar files)
# ---------------------------------------------------------------------------
echo "Copying themes..."
(cd "$THEMES_SRC" && find . -not -name "*.uaem") | while IFS= read -r f; do
    src="$THEMES_SRC/$f"
    dst="$PKG/themes/$f"
    if [ -d "$src" ]; then
        mkdir -p "$dst"
    else
        mkdir -p "$(dirname "$dst")"
        cp "$src" "$dst"
    fi
done

# ---------------------------------------------------------------------------
# Documentation (guide/readme + their icons, side by side at package root --
# the Install script's (infos) copyfiles option picks up the matching
# "<name>.info" automatically from here, same convention as EmojiGear's own
# Install script)
# ---------------------------------------------------------------------------
echo "Copying documentation..."
cp "$SCRIPT_DIR/FriendSh3ep.guide"            "$PKG/FriendSh3ep.guide"
cp "$INSTALLER_SRC/FriendSh3ep.guide.info"   "$PKG/FriendSh3ep.guide.info"
cp "$SCRIPT_DIR/FriendSh3ep.readme"           "$PKG/FriendSh3ep.readme"
cp "$INSTALLER_SRC/FriendSh3ep.readme.info"  "$PKG/FriendSh3ep.readme.info"
cp "$SCRIPT_DIR/LICENSE"                      "$PKG/LICENSE"

# ---------------------------------------------------------------------------
# Optional webp.datatype (offered by the Install script when the user has
# none). Copied as the whole WebPDT package so its licenses, readme and
# standalone Install_WebPDT travel with it.
# ---------------------------------------------------------------------------
if [ -f "$WEBPDT_PKG/Classes/DataTypes/webp.datatype" ] && \
   [ -f "$WEBPDT_PKG/Devs/DataTypes/WebP" ]; then
    echo "Copying webp.datatype package..."
    mkdir -p "$PKG/WebPDT"
    cp -R "$WEBPDT_PKG/." "$PKG/WebPDT/"
    find "$PKG/WebPDT" -name "*.uaem" -exec rm -f {} +
else
    echo "WARNING: webp.datatype package not found in $WEBPDT_PKG" >&2
    echo "         (build it with 'cmake --build buildAmiga --target dist' in WebPDt)." >&2
    echo "         The package will not offer to install it." >&2
fi

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
echo ""
echo "Package ready in: $PKG"
echo ""
echo "Contents:"
find "$PKG" -not -type d | sort | sed "s|$PKG/||"
echo ""
echo "To create an LHA archive:"
echo "  cd \"$PKG\" && lha a ../FriendSh3ep1.2.lha *"
