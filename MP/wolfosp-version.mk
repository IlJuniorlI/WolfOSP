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
# to the version (1.0_GIT_<commit>-<commit date>) unless it is made with
# GIT_REV= (the release script does that). The release script names and
# dates the release zips and their files from these two lines too.
#
# The OSP release a package carries keeps its own version and date (OSP's
# gamedate, set by OSP's build): an OSP update needs no change here.
#
# A version bump:
#   1. WOLFOSP_VERSION and WOLFOSP_DATE below (the date: the release day);
#   2. misc/osp/make-release.sh <OSP release zip>, which builds from a clean
#      checkout without the git suffix and fills the version and date into
#      README-WolfOSP.txt and the zip names;
#   3. a tag wolfosp-<version> on the release commit.
# Nothing else holds the version or the date.
WOLFOSP_VERSION = 1.0.2
WOLFOSP_DATE = 2026-12-10
