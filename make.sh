#!/usr/bin/env bash
# Build the NDS ROM by running build.py inside the project's Python venv.
# Forwards any extra arguments to build.py (e.g. ./make.sh --ninja, --graph).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# (HLDS_VENV: a venv somewhere else -- the build container has its own.)
VENV_DIR="${HLDS_VENV:-${SCRIPT_DIR}/env}"

if [ ! -f "${VENV_DIR}/bin/activate" ]; then
    echo "ERROR: Python venv not found at ${VENV_DIR}." >&2
    echo "Run ./setup-env.sh first." >&2
    exit 1
fi

# shellcheck disable=SC1091
source "${VENV_DIR}/bin/activate"

# BlocksDS lives under the Wonderful toolchain. Export the toolchain env here
# (with fallbacks) so the build works even from shells that never sourced
# ~/.bashrc -- e.g. IDE terminals / task runners. Without BLOCKSDS, architectds
# silently defaults to /opt/blocksds/core and the ARM7 core ELF
# (arm7_dswifi_maxmod.elf) can't be found. ${VAR:-default} keeps any value an
# already-configured shell provides.
export WONDERFUL_TOOLCHAIN="${WONDERFUL_TOOLCHAIN:-/opt/wonderful}"
# The BlocksDS the game is built with is pinned (docker/versions.env,
# tools/blocksds_pin.py): the first of these that is that version. A newer
# libnds elsewhere -- BLOCKSDS from ~/.bashrc -- is passed over, not used.
BLOCKSDS_CANDIDATES=("${HLDS_BLOCKSDS:-}" "${BLOCKSDS:-}"
                     "${WONDERFUL_TOOLCHAIN}/thirdparty/blocksds/core" /opt/blocksds/core)
if pinned="$(python "${SCRIPT_DIR}/tools/blocksds_pin.py" --pick "${BLOCKSDS_CANDIDATES[@]}")"; then
    export BLOCKSDS="${pinned}"
elif [ -z "${HLDS_BLOCKSDS_ANY:-}" ]; then
    echo "ERROR: no BlocksDS $(python "${SCRIPT_DIR}/tools/blocksds_pin.py") found (looked in:" \
         "${BLOCKSDS_CANDIDATES[*]})." >&2
    echo "Install that release (docker/versions.env) and set HLDS_BLOCKSDS," \
         "or HLDS_BLOCKSDS_ANY=1." >&2
    exit 1
else
    export BLOCKSDS="${HLDS_BLOCKSDS:-${BLOCKSDS:-${WONDERFUL_TOOLCHAIN}/thirdparty/blocksds/core}}"
fi
export BLOCKSDSEXT="${BLOCKSDSEXT:-${WONDERFUL_TOOLCHAIN}/thirdparty/blocksds/external}"
export PATH="${WONDERFUL_TOOLCHAIN}/bin:${PATH}"

cd "${SCRIPT_DIR}"

# The DSP program (DSi audio), if the Teak toolchain is there to build it:
# made into a C array the ARM9 links (source/audio/DspProgram.gen.cpp). With
# no toolchain the array is empty and the game does without the DSP.
python tools/dspsim/embed.py
# The build's name (source/BuildId.gen.cpp), shown on the crash screen.
BUILD_ID="$(python tools/buildid.py)"
# The UI text (source/ui/UiText.gen.*: tools/uitext.py, from text/ui/), and
# its rule held: what uiText gives is never kept (tools/uitext_check.py).
python tools/uitext.py
python tools/uitext_check.py

# THE GAMES, one ROM each (build.py: Half-Life's here, the others in
# roms/<game>/), built one after another -- never two builds at once: the
# memory. HLDS_GAMES=hl (or bshift, gearbox, hunger, decay) for one.
GAMES="${HLDS_GAMES:-hl bshift gearbox hunger decay}"
ELFS=()
for game in ${GAMES}; do
    case "${game}" in
        hl) dir=.; rom=half-life-nds-port.nds ;;
        bshift) dir=roms/bshift; rom=blue-shift-nds-port.nds ;;
        gearbox) dir=roms/gearbox; rom=opposing-force-nds-port.nds ;;
        hunger) dir=roms/hunger; rom=they-hunger-nds-port.nds ;;
        decay) dir=roms/decay; rom=decay-nds-port.nds ;;
        *) echo "ERROR: no game '${game}' (HLDS_GAMES: hl bshift gearbox hunger decay)" >&2; exit 1 ;;
    esac
    (cd "${dir}" && python build.py "$@")
    # The Download Play child (child/build.py): the same code built again for
    # a console that has no card -- Half-Life's (child/), and Opposing Force's
    # and Decay's (roms/gearbox/child/, roms/decay/child/: a DSi's, held to
    # Download Play's own limit only).
    # After the parent, whose ARM7 program it uses.
    child=""
    case "${game}" in
        hl) child=child; childrom=hl-child; sizeargs=() ;;
        gearbox) child=roms/gearbox/child; childrom=of-child; sizeargs=(--dsi) ;;
        decay) child=roms/decay/child; childrom=decay-child; sizeargs=(--dsi) ;;
    esac
    if [ -n "${child}" ]; then
        (cd "${child}" && python build.py "$@")
        python tools/child_size.py "${child}/build/arm9/arm9.elf" ${sizeargs[@]+"${sizeargs[@]}"}
        # ... made into what can be sent: DSi mode where the console allows
        # it, a plain DS program where it does not (tools/dlp_twl_child.py).
        PATH="${WONDERFUL_TOOLCHAIN}/toolchain/gcc-arm-none-eabi/bin:${PATH}" python tools/dlp_twl_child.py \
            "${child}/out/${childrom}.nds" "${child}/build/arm9/arm9.elf" "${child}/out/${childrom}-twl.nds"
        # ... and the parent again, now carrying the child to send (dlplay/child.nds).
        (cd "${dir}" && python build.py "$@")
    fi
    elf="${dir}/build/arm9/arm9.elf"
    # Its ARM9 image without the overlays (tools/ovl.py): ndstool left them
    # out. And the ROM's own overlay table and files are the program's
    # (HLDS_OVL_PACK: there is none, the overlays being packed in NitroFS).
    if [ -f "${rom}" ]; then
        python tools/ovl.py romcheck --rom "${rom}" --elf "${elf}" \
            --manifest "${dir}/build/ld/overlays.json" --mode "$([ -n "${HLDS_OVL_PACK:-}" ] && echo pack || echo rom)"
    fi
    # The ELFs of every build, by its name, for looking up a crash screen's
    # addresses afterwards (arm-none-eabi-addr2line -e build/elf/<name>/arm9.elf;
    # roms/<game>/build/elf/... for the other games); the last twelve kept.
    # With the families' (build/<family>/<family>.elf): an address in one is
    # its ELF's at the offset from where it was loaded.
    if [ -f "${elf}" ]; then
        ELFS+=("${elf}")
        archive="${dir}/build/elf"
        mkdir -p "${archive}/${BUILD_ID}"
        cp "${elf}" "${archive}/${BUILD_ID}/"
        for family in boss military net ps2 shift opfor opforboss; do
            if [ -f "${dir}/build/${family}/${family}.elf" ]; then
                cp "${dir}/build/${family}/${family}.elf" "${archive}/${BUILD_ID}/"
            fi
        done
        # ... and the Download Play child's, built from the same tree (so with
        # the same name on its crash screen), in child/ beside them.
        if [ -n "${child}" ] && [ -f "${child}/build/arm9/arm9.elf" ]; then
            mkdir -p "${archive}/${BUILD_ID}/child"
            cp "${child}/build/arm9/arm9.elf" "${child}/build/arm9/arm9.map" "${archive}/${BUILD_ID}/child/"
            for family in boss military; do
                if [ -f "${child}/build/${family}/${family}.elf" ]; then
                    cp "${child}/build/${family}/${family}.elf" "${archive}/${BUILD_ID}/child/"
                fi
            done
        fi
        ls -1t "${archive}" | tail -n +13 | while read -r old; do
            rm -rf "${archive:?}/${old:?}"
        done
        # What the fast memories hold and who still calls the library's
        # arithmetic, in a line (tools/arm9-report.sh for all of it).
        tools/arm9-report.sh --summary "${elf}" || true
    fi
    # The ARM7 program loaded where it runs, every section (tools/arm7_ld.py).
    python tools/arm7_ld.py check "${dir}/build/arm7/arm7.elf"
done
# No interrupt handler may reach the divider or the square-root unit (AGENTS.md).
for elf in child/build/arm9/arm9.elf roms/gearbox/child/build/arm9/arm9.elf roms/decay/child/build/arm9/arm9.elf; do
    if [ -f "${elf}" ]; then
        ELFS+=("${elf}")
    fi
done
if [ "${#ELFS[@]}" -gt 0 ]; then
    python tools/irq-divider.py "${ELFS[@]}"
fi
