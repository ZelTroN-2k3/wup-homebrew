#include <stdint.h>
#include <string.h>
#include "common.h"
#include "movie.h"
#include "gfxapi.h"
#include "entypes.h"

/*************************************************************************
ANIM_Render () - Renders an ANIM FRAME (alignment-safe for ARMv5TE)
 *************************************************************************/
void 
ANIM_Render(
	ANIMLINE *inmem
)
{
	const uint8_t *p = (const uint8_t *)inmem;
	for (;;)
	{
		ANIMLINE hdr;
		memcpy(&hdr, p, sizeof(hdr));
		if (!LE_USHORT(hdr.opt))
			break;

		int l = LE_USHORT(hdr.length);
		int off = LE_USHORT(hdr.offset);

		p += sizeof(ANIMLINE);

		if (off >= 0 && l > 0 && off + l <= SCREENWIDTH * SCREENHEIGHT)
			memcpy(&displaybuffer[off], p, l);

		p += l;
	}
}
