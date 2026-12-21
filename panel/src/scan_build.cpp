// Scan data for the counted scan. See scan_build.h and scan_logic.h.

#include "scan_build.h"
#include "bank_logic.h"
#include "constants.h"
#include "layout.h"
#include "plane_build.h"
#include "protocol.h"

// Globals defined in this TU and declared extern in scan_build.h.
uint32_t cycles_per_us  = 150;        // overwritten in setup1() from clock_get_hz()
uint32_t scan_plane_data[PANEL_SIZE][SCAN_PLANES][2];


// Which pixel of the Pattern's matrix sits behind each schematic (row,
// column). Made once in setup1(), after init_index_maps().
static PlaneBuild::PixelMap s_pixel_map;
static bool s_pixel_map_ready = false;
static_assert(PlaneBuild::kSize == PANEL_SIZE, "plane_build.h assumes a 20 x 20 panel");
static_assert(Scan::kSize == PANEL_SIZE, "scan_logic.h assumes a 20 x 20 panel");
static_assert(PlaneBuild::kRounds == Scan::kRounds, "plane_build.h: rounds of the counted scan");
static_assert(!PixelMatrix::IsRowMajor, "the pixel map below assumes a column-major matrix");
void plane_build_init() {
    // Eigen stores the matrix column-major: pixel (lr, lc) is data()[lr + 20 * lc].
    PlaneBuild::make_map(layout_to_sch_row, layout_to_sch_col, 1, PANEL_SIZE, s_pixel_map);
    s_pixel_map_ready = true;
}


int precompute_scan_data(Pattern &pat, const Scan::Units &units) {
    if (!s_pixel_map_ready) {              // never, after setup1(): stay dark
        for (int r = 0; r < PANEL_SIZE; r++) {
            for (int p = 0; p < SCAN_PLANES; p++) {
                scan_plane_data[r][p][0] = 0;
                scan_plane_data[r][p][1] = 0;
            }
        }
        return SCAN_PLANES;
    }
    bool gray2 = (pat.gray_level() == GrayLevel::Gray_2);

    // Per schematic row: the 60 planes straight from the row's level masks
    // (plane_build.h). The same table as Scan::add_pixel() +
    // Scan::row_planes() make, which the host tests compare it with. Every
    // call writes all 60 planes of all 20 rows.
    const uint8_t *pix = pat.matrix().data();
    for (int r = 0; r < PANEL_SIZE; r++) {
        PlaneBuild::counted_row_planes(pix, s_pixel_map.offs[r], gray2, units.mask,
                                       units.delay, scan_plane_data[r]);
    }
    return SCAN_PLANES;
}
