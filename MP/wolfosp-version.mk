# WolfOSP's version and release date. They are set here and nowhere else:
# change both on every version bump.
#
# The build compiles them into the engine: the "version" cvar (in
# serverinfo) and the console's first line at startup show
#   WolfOSP <WOLFOSP_VERSION> <platform> <WOLFOSP_DATE>
# and "WolfOSP.x86 -v" (WolfOSPded.x86 -v)
#   WolfOSP <WOLFOSP_VERSION> client (<WOLFOSP_DATE>)
#   WolfOSP <WOLFOSP_VERSION> dedicated server (<WOLFOSP_DATE>)
# and every binary of a release says the same date, whatever day it was
# compiled. The version is letters, digits and . + - only, and the date
# YYYY-MM-DD: both go into file names and the compiler's command line (the
# release script checks them). A build from a git checkout adds the commit
# to the version (<version>_GIT_<commit>-<commit date>) unless it is made with
# GIT_REV= (the release script does that). The release script names and
# dates the release zips, the Windows installer and their files from these
# two lines too.
#
# The OSP release a package carries keeps its own version and date (OSP's
# gamedate, set by OSP's build): an OSP update needs no change here.
#
# A version bump:
#   1. WOLFOSP_VERSION and WOLFOSP_DATE below (the date: the release day),
#      and by hand, in the same commit: the versions in README-WolfOSP.txt's
#      "To upgrade" part, the underline of its title if the
#      version's length changes, notes of its that name a version (as the
#      rebuilt stock pack's in 3.), kept true or taken out, and if the OSP
#      release is new, the OSP version the READMEs name and its osp-bin's
#      name (osp-binNN.pk3); and in the list of old files in
#      misc/osp/installer/make-installer.sh the last release's
#      osp/wolfosp-<version>.dat, and its osp-bin if the OSP release is
#      new. What changes in README-WolfOSP.txt changes in its translations
#      too (README-WolfOSP.de.txt, .es.txt);
#   2. misc/osp/make-release.sh <OSP release zip>, which builds from a clean
#      checkout (step 1 committed) without the git suffix and makes the zips
#      and the installer (WolfOSP-<version>-win32-setup.exe), the version
#      and date filled into README-WolfOSP.txt, the file names and the
#      installer's version resource;
#   3. before the release page is public, the pack site
#      (https://download.wolfosp.com/packs/, where the installer
#      downloads from) serves the very packs of the release's key files
#      (misc/osp/*.pakkey): the installer keeps a pack only when it is the
#      one its key file allows. To check, make-pakkey.py on each pack
#      downloaded from the site gives its misc/osp/NAME.pakkey. A key file
#      added or changed also needs README-WolfOSP.txt's list of packs (4.)
#      and pack_info in misc/osp/installer/make-installer.sh (the name, the
#      number of custom maps) to match;
#   4. a tag wolfosp-<version> on the release commit, pushed with it;
#   5. the release page, on that tag, gets the zips, the installer and
#      OpenAL Soft's source tarball, which licences-README.txt says it
#      carries (MP/code/libs/README.txt says where it is from).
# Apart from such notes, nothing else holds the version or the date.
WOLFOSP_VERSION = 1.0.6
WOLFOSP_DATE = 2026-12-23
