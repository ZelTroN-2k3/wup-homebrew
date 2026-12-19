
/**
 *
 * @file file.cpp
 *
 * Part of the OpenJazz project
 *
 * @par History:
 * - 23rd August 2005: Created main.c
 * - 22nd July 2008: Created util.c from parts of main.c
 * - 3rd February 2009: Renamed util.c to util.cpp
 * - 3rd February 2009: Created file.cpp from parts of util.cpp
 *
 * @par Licence:
 * Copyright (c) 2005-2017 AJ Thomson
 * Copyright (c) 2015-2026 Carsten Teibes
 *
 * OpenJazz is distributed under the terms of
 * the GNU General Public License, version 2.0
 *
 * @par Description:
 * Deals with files.
 *
 */


#include "file.h"

#include "io/gfx/video.h"
#include "util.h"
#include "io/log.h"

#include "SDL_wrapper.h"
#include <string.h>
#include <unistd.h>
#include <miniz.h>
#ifdef __WUP__
#include <ctype.h>
#include <sys/stat.h>
#include "wup.h"
#include "wup_jazz.h"

/* ---------------- Block-Compressed JPAK Reader (16 KB chunks, 1 shared FILE*) ---------------- */
#define JPAK_BLOCK_MAX 16384u

typedef struct {
	char name[28];
	uint32_t raw_size;
	uint32_t first_block;
	uint32_t num_blocks;
} jpak_entry_t;

typedef struct {
	uint32_t offset;
	uint32_t comp_size_flags;
} jpak_block_t;

static FILE *jpak_fp = nullptr;
static uint32_t jpak_file_count = 0;
static uint32_t jpak_block_size = JPAK_BLOCK_MAX;
static jpak_entry_t *jpak_entries = nullptr;
static jpak_block_t *jpak_blocks = nullptr;
static uint8_t jpak_cache[JPAK_BLOCK_MAX];
static uint8_t jpak_comp[JPAK_BLOCK_MAX];
static int jpak_cache_block = -1;
static int jpak_ready = 0;

static int jpak_init(void) {
	if (jpak_ready) return 1;
	const char *pp = wup_jazz_pak_path();
	if (!pp || !pp[0]) return 0;
	jpak_fp = fopen(pp, "rb");
	if (!jpak_fp) return 0;

	uint32_t hdr[4];
	if (fread(hdr, 4, 4, jpak_fp) != 4 || memcmp(&hdr[0], "JPAK", 4) != 0) {
		fclose(jpak_fp); jpak_fp = nullptr; return 0;
	}
	jpak_file_count = hdr[1];
	jpak_block_size = hdr[2];
	uint32_t toc_off = hdr[3];
	if (jpak_file_count == 0 || jpak_file_count > 256 || jpak_block_size > JPAK_BLOCK_MAX) {
		fclose(jpak_fp); jpak_fp = nullptr; return 0;
	}
	fseek(jpak_fp, (long)toc_off, SEEK_SET);
	jpak_entries = (jpak_entry_t *)malloc(jpak_file_count * sizeof(jpak_entry_t));
	if (!jpak_entries || fread(jpak_entries, sizeof(jpak_entry_t), jpak_file_count, jpak_fp) != jpak_file_count) {
		free(jpak_entries); jpak_entries = nullptr; fclose(jpak_fp); jpak_fp = nullptr; return 0;
	}
	uint32_t total_blocks = 0;
	for (uint32_t i = 0; i < jpak_file_count; i++) {
		uint32_t endb = jpak_entries[i].first_block + jpak_entries[i].num_blocks;
		if (endb > total_blocks) total_blocks = endb;
	}
	jpak_blocks = (jpak_block_t *)malloc(total_blocks * sizeof(jpak_block_t));
	if (!jpak_blocks || fread(jpak_blocks, sizeof(jpak_block_t), total_blocks, jpak_fp) != total_blocks) {
		free(jpak_blocks); jpak_blocks = nullptr; free(jpak_entries); jpak_entries = nullptr;
		fclose(jpak_fp); jpak_fp = nullptr; return 0;
	}
	jpak_cache_block = -1;
	jpak_ready = 1;
	return 1;
}

static int jpak_find(const char *name) {
	if (!jpak_init() || !name) return -1;
	const char *base = strrchr(name, '/');
	if (base) name = base + 1;
	char lower[32];
	size_t n = strlen(name);
	if (n >= sizeof lower) n = sizeof lower - 1;
	for (size_t i = 0; i < n; i++) lower[i] = (char)tolower((unsigned char)name[i]);
	lower[n] = '\0';
	for (uint32_t i = 0; i < jpak_file_count; i++) {
		if (strcmp(jpak_entries[i].name, lower) == 0) return (int)i;
	}
	return -1;
}

static int jpak_load_block(int gblk, uint32_t expected_raw) {
	if (jpak_cache_block == gblk) return 1;
	const jpak_block_t *b = &jpak_blocks[gblk];
	uint32_t stored = b->comp_size_flags & 0x7FFFFFFFu;
	uint32_t is_comp = (b->comp_size_flags >> 31) & 1u;
	if (fseek(jpak_fp, (long)b->offset, SEEK_SET) != 0) return 0;
	if (is_comp) {
		if (stored > sizeof(jpak_comp) || fread(jpak_comp, 1, stored, jpak_fp) != stored) return 0;
		unsigned out_len = expected_raw;
		if (wup_inflate(jpak_cache, &out_len, jpak_comp, stored) != 0) return 0;
	} else {
		if (stored > sizeof(jpak_cache) || fread(jpak_cache, 1, stored, jpak_fp) != stored) return 0;
	}
	jpak_cache_block = gblk;
	return 1;
}

size_t File::readBytes(void *dst, size_t n) {
	if (pakEntry < 0) return fread(dst, 1, n, file);
	const jpak_entry_t *e = &jpak_entries[pakEntry];
	if (pakPos >= e->raw_size) return 0;
	uint32_t avail = e->raw_size - pakPos;
	if (n > avail) n = avail;
	uint8_t *out = (uint8_t *)dst;
	size_t done = 0;
	while (done < n) {
		uint32_t lb = pakPos / jpak_block_size;
		uint32_t boff = pakPos % jpak_block_size;
		uint32_t b_raw = e->raw_size - lb * jpak_block_size;
		if (b_raw > jpak_block_size) b_raw = jpak_block_size;
		if (!jpak_load_block((int)(e->first_block + lb), b_raw)) return done;
		uint32_t take = b_raw - boff;
		if (take > n - done) take = (uint32_t)(n - done);
		memcpy(out + done, jpak_cache + boff, take);
		done += take;
		pakPos += take;
	}
	return done;
}

int File::readByte() {
	if (pakEntry < 0) return fgetc(file);
	uint8_t c = 0;
	if (readBytes(&c, 1) != 1) return EOF;
	return (int)c;
}
#endif

#if !(defined(_WIN32) || defined(WII) || defined(PSP))
    #define UPPERCASE_FILENAMES
    #define LOWERCASE_FILENAMES
#endif


/**
 * Try opening a file from the available paths.
 *
 * @param name File name
 * @param pathType Kind of directory
 * @param write Whether or not the file can be written to
 */
File::File (const char* name, int pathType, bool write) :
	file(nullptr), filePath(nullptr), forWriting(write)
#ifdef __WUP__
	, pakEntry(-1), pakPos(0)
#endif
{
#ifdef __WUP__
	if (!write && (pathType == PATH_TYPE_ANY || (pathType & (PATH_TYPE_GAME | PATH_TYPE_SYSTEM)))) {
		int idx = jpak_find(name);
		if (idx >= 0) {
			pakEntry = idx;
			pakPos = 0;
			filePath = createString(name);
			return;
		}
	}
#endif

	Path* path = gamePaths.paths;

	while (path) {

		// skip other paths
		if (pathType != PATH_TYPE_ANY && (path->pathType & pathType) != pathType) {
			path = path->next;
			continue;
		}

		// only allow certain write paths
		if (!write || (pathType & (PATH_TYPE_CONFIG|PATH_TYPE_TEMP)) > 0) {
			if (open(path->path, name, write)) return;
		} else LOG_FATAL("Not allowed to write to %s", name);

		path = path->next;

	}

	LOG_WARN("Could not open file: %s", name);

	OJ_THROW(E_FILE);

}


/**
 * Delete the file object.
 */
File::~File () {

	if (file) fclose(file);

	LOG_TRACE("Closed file: %s", filePath);

	delete[] filePath;

}


/**
 * Try opening a file from the given path
 *
 * @param path Directory path
 * @param name File name
 * @param write Whether or not the file can be written to
 */
bool File::open (const char* path, const char* name, bool write) {
	const char *fileMode = write ? "wb": "rb";

	// Create the file path for the given directory
	filePath = createString(path, name);

	// Open the file from the path
	file = fopen(filePath, fileMode);

#ifdef UPPERCASE_FILENAMES
	if (!file) {
		uppercaseString(filePath + strlen(path));
		file = fopen(filePath, fileMode);
	}
#endif

#ifdef LOWERCASE_FILENAMES
	if (!file) {
		lowercaseString(filePath + strlen(path));
		file = fopen(filePath, fileMode);
	}
#endif

	if (file) {
		LOG_DEBUG("Opened file: %s", filePath);

		return true;
	}

	delete[] filePath;

	return false;
}


/**
 * Check if a file exists.
 *
 * @param fileName The file to check
 * @param pathType Kind of directory
 *
 * @return Whether or not the file exists
 */
bool File::exists (const char * fileName, int pathType) {
#ifdef __WUP__
	if (pathType == PATH_TYPE_ANY || (pathType & (PATH_TYPE_GAME | PATH_TYPE_SYSTEM))) {
		if (jpak_find(fileName) >= 0) return true;
	}
	struct stat st;
	char fullPath[256];
	snprintf(fullPath, sizeof fullPath, "%s/%s", wup_jazz_savedir(), fileName);
	return (stat(fullPath, &st) == 0);
#else
	/* FIXME: This currently duplicates code from Constructor/Destructor
	 * and open() method. Maybe merge this into a common function.
	 */

	bool exists = false;

	Path* path = gamePaths.paths;
	while (path) {
		// skip other paths
		if (pathType != PATH_TYPE_ANY && (path->pathType & pathType) != pathType) {
			path = path->next;
			continue;
		}

		// Create the file path for the given directory
		char *fullPath = createString(path->path, fileName);

		// Open the file from the path
		int res = access(fullPath, F_OK);

#ifdef UPPERCASE_FILENAMES
		if (res != 0) {
			uppercaseString(fullPath + strlen(path->path));
			res = access(fullPath, F_OK);
		}
#endif

#ifdef LOWERCASE_FILENAMES
		if (res != 0) {
			lowercaseString(fullPath + strlen(path->path));
			res = access(fullPath, F_OK);
		}
#endif

		delete[] fullPath;

		if(res == 0) {
			exists = true;

			break;
		}

		path = path->next;
	}

	return exists;
#endif
}

int File::getSize () {
#ifdef __WUP__
	if (pakEntry >= 0) return (int)jpak_entries[pakEntry].raw_size;
#endif
	int pos, size;

	pos = ftell(file);

	fseek(file, 0, SEEK_END);

	size = ftell(file);

	fseek(file, pos, SEEK_SET);

	return size;

}


/**
 * Get the current read/write location within the file.
 *
 * @return The current location
 */
int File::tell () {
#ifdef __WUP__
	if (pakEntry >= 0) return (int)pakPos;
#endif
	return ftell(file);

}


/**
 * Set the read/write location within the file.
 *
 * @param offset The new offset
 * @param reset Whether to offset from the current location or the start of the file
 */
void File::seek (int offset, bool reset) {
#ifdef __WUP__
	if (pakEntry >= 0) {
		int np = reset ? offset : ((int)pakPos + offset);
		if (np < 0) np = 0;
		if ((uint32_t)np > jpak_entries[pakEntry].raw_size) np = (int)jpak_entries[pakEntry].raw_size;
		pakPos = (uint32_t)np;
		return;
	}
#endif
	fseek(file, offset, reset ? SEEK_SET: SEEK_CUR);

}

int File::seek (int offset, int origin) {
#ifdef __WUP__
	if (pakEntry >= 0) {
		int base = (origin == SEEK_SET) ? 0 : (origin == SEEK_CUR ? (int)pakPos : (int)jpak_entries[pakEntry].raw_size);
		int np = base + offset;
		if (np < 0) np = 0;
		if ((uint32_t)np > jpak_entries[pakEntry].raw_size) np = (int)jpak_entries[pakEntry].raw_size;
		pakPos = (uint32_t)np;
		return 0;
	}
#endif
	return fseek(file, offset, origin);
}

int File::read (void *buffer, int size, int count) {
#ifdef __WUP__
	if (pakEntry >= 0) {
		if (size <= 0 || count <= 0) return 0;
		size_t got = readBytes(buffer, (size_t)size * (size_t)count);
		return (int)(got / (size_t)size);
	}
#endif
	return fread(buffer, size, count, file);
}


/**
 * Load an unsigned char from the file.
 *
 * @return The value read
 */
unsigned char File::loadChar () {
#ifdef __WUP__
	return (unsigned char)readByte();
#else
	return fgetc(file);
#endif
}


void File::storeChar (const unsigned char val) {

	fputc(val, file);

}


/**
 * Load an unsigned short int from the file.
 *
 * @return The value read
 */
unsigned short int File::loadShort () {

	unsigned short int val;
#ifdef __WUP__
	val = readByte();
	val += readByte() << 8;
#else
	val = fgetc(file);
	val += fgetc(file) << 8;
#endif
	return val;

}


/**
 * Load an unsigned short int with an upper limit from the file.
 *
 * @return The value read
 */
unsigned short int File::loadShort (unsigned short int max) {

	unsigned short int val;

	val = loadShort();

	if (val > max) {

		LOG_ERROR("Oversized value %d>%d in file %s", val, max, filePath);

		return max;

	}

	return val;

}


void File::storeShort (const unsigned short int val) {

	fputc(val & 255, file);
	fputc(val >> 8, file);

}


/**
 * Load a signed int from the file.
 *
 * @return The value read
 */
signed int File::loadInt () {

	unsigned int val;
#ifdef __WUP__
	val = readByte();
	val += readByte() << 8;
	val += readByte() << 16;
	val += readByte() << 24;
#else
	val = fgetc(file);
	val += fgetc(file) << 8;
	val += fgetc(file) << 16;
	val += fgetc(file) << 24;
#endif
	return *((signed int *)&val);

}


void File::storeInt (const signed int val) {

	unsigned int uval;

	uval = *((unsigned int *)&val);

	fputc(uval & 255, file);
	fputc((uval >> 8) & 255, file);
	fputc((uval >> 16) & 255, file);
	fputc(uval >> 24, file);

}


/**
 * Load a string with given length from the file.
 *
 * @return The new string
 */
char * File::loadString (int length) {
	char *string = new char[length + 1];
	int res = (int)readBytes(string, (size_t)length);

	if (res != length)
		LOG_ERROR("Could not read whole string (%d of %d bytes read)", res, length);

	string[length] = '\0';

	return string;
}


void File::storeString (const char *string) {
	int length = strlen(string);

	storeData(string, length);
}


void File::storeData (const void* data, int length) {

	if(!forWriting) {
		LOG_ERROR("File %s not opened for writing!", filePath);
		return;
	}

	fwrite (data, length, 1, file);

}


/**
 * Load a block of uncompressed data from the file.
 *
 * @param length The length of the block
 *
 * @return Buffer containing the block of data
 */
unsigned char * File::loadBlock (int length) {

	unsigned char *buffer;

	buffer = new unsigned char[length];

	int res = (int)readBytes(buffer, (size_t)length);

	if (res != length)
		LOG_ERROR("Could not read whole block (%d of %d bytes read)", res, length);

	return buffer;

}


/**
 * Load a block of RLE compressed data from the file.
 *
 * @param length The length of the uncompressed block
 * @param checkSize Whether or not the RLE block is terminated
 *
 * @return Buffer containing the uncompressed data
 */
unsigned char* File::loadRLE (int length, bool checkSize) {
	int size = 0;

	if (checkSize) {
		// Determine the offset that follows the block
		size = loadShort();
	}
	int start = tell();

	unsigned char* buffer = new unsigned char[length];

	int pos = 0;
	while (pos < length) {
		unsigned char code = loadChar();
		unsigned char amount = code & 127;

		if (code & 128) { // repeat
			unsigned char value = loadChar();

			if (pos + amount >= length) break;

			memset(buffer + pos, value, amount);
			pos += amount;
		} else if (amount) { // copy
			if (pos + amount >= length) break;

			readBytes(buffer + pos, (size_t)amount);
			pos += amount;
		} else { // end marker
			buffer[pos++] = loadChar();
			break;
		}
	}

	if (checkSize) {
		if (tell() != start + size)
			LOG_DEBUG("RLE block has incorrect size: %d vs. %d", tell() - start, size);

		seek(start + size, true);
	} else {
		LOG_MAX("RLE block was %d bytes long", tell() - start);
	}

	return buffer;

}


/**
 * Skip past a block of RLE compressed data in the file.
 */
void File::skipRLE () {

	int next;

	next = readByte();
	next += readByte() << 8;

	seek(next, false);

}


/**
 * Load a block of LZ compressed data from the file.
 *
 * @param compressedLength The length of the compressed block
 * @param length The length of the uncompressed block
 *
 * @return Buffer containing the uncompressed data
 */
unsigned char* File::loadLZ (int compressedLength, int length) {

	unsigned char* compressedBuffer;
	unsigned char* buffer;

	compressedBuffer = loadBlock(compressedLength);

	buffer = new unsigned char[length];

	uncompress(buffer, (unsigned long int *)&length, compressedBuffer, compressedLength);

	delete[] compressedBuffer;

	return buffer;

}


/**
 * Load a terminated string from the file.
 *
 * @param maxSize maximum length of field in the file
 *
 * @return The new string
 */
char * File::loadTerminatedString (int maxSize) {
	char *string;
	int length = loadChar();

	if (maxSize > 0 && length > maxSize) {
		LOG_WARN("Trimming oversized terminated string (%d > %d)", length, maxSize);
		length = maxSize;
	}

	if (length) {
		string = loadString(length);
	} else {
		string = new char[1];
		string[0] = '\0';
	}

	// Skip until end of field
	if(maxSize > length) {
		seek(maxSize - length);
	}

	return string;
}


/**
 * Load a 8.3 file name from the file.
 *
 * @return The new string
 */
char * File::loadFileName () {
	int length = 0;
	char *string = new char[13];

	for (int i = 0; i < 9; i++) {
		string[i] = loadChar();

		if (string[i] == '.') {
			string[++i] = loadChar();
			string[++i] = loadChar();
			string[++i] = loadChar();
			i++;

			break;
		}

		length = i;
	}

	string[length] = 0;

	return string;
}


/**
 * Load RLE compressed graphical data from the file.
 *
 * @param width The width of the image to load
 * @param height The height of the image to load
 * @param checkSize Whether or not the RLE block is terminated
 *
 * @return SDL surface containing the loaded image
 */
SDL_Surface* File::loadSurface (int width, int height, bool checkSize) {

	SDL_Surface* surface;
	unsigned char* pixels;

	pixels = loadRLE(width * height, checkSize);

	surface = video.createSurface(pixels, width, height);

	delete[] pixels;

	return surface;

}


/**
 * Load a block of scrambled pixel data from the file.
 *
 * @param length The length of the block
 *
 * @return Buffer containing the de-scrambled data
 */
unsigned char* File::loadPixels  (int length) {

	unsigned char* pixels;
	unsigned char* sorted;
	int count;

	sorted = new unsigned char[length];

	pixels = loadBlock(length);

	// Rearrange pixels in correct order
	for (count = 0; count < length; count++) {

		sorted[count] = pixels[(count >> 2) + ((count & 3) * (length >> 2))];

	}

	delete[] pixels;

	return sorted;

}


/**
 * Load a block of scrambled and masked pixel data from the file.
 *
 * @param length The length of the block
 * @param key The transparent pixel value
 *
 * @return Buffer containing the de-scrambled data
 */
unsigned char* File::loadPixels (int length, int key) {

	unsigned char* pixels;
	unsigned char* sorted;
	unsigned char mask = 0;
	int count;


	sorted = new unsigned char[length];
	pixels = new unsigned char[length];


	// Read the mask
	// Each mask pixel is either 0 or 1
	// Four pixels are packed into the lower end of each byte
	for (count = 0; count < length; count++) {

		if (!(count & 3)) mask = readByte();
		pixels[count] = (mask >> (count & 3)) & 1;

	}

	// Pixels are loaded if the corresponding mask pixel is 1, otherwise
	// the transparent index is used. Pixels are scrambled, so the mask
	// has to be scrambled the same way.
	for (count = 0; count < length; count++) {

		sorted[(count >> 2) + ((count & 3) * (length >> 2))] = pixels[count];

	}

	// Read pixels according to the scrambled mask
	for (count = 0; count < length; count++) {

		// Use the transparent pixel
		pixels[count] = key;

		if (sorted[count] == 1) {

			// The unmasked portions are transparent, so no masked
			// portion should be transparent.
			while (pixels[count] == key) pixels[count] = readByte();

		}

	}

	// Rearrange pixels in correct order
	for (count = 0; count < length; count++) {

		sorted[count] = pixels[(count >> 2) + ((count & 3) * (length >> 2))];

	}

	delete[] pixels;

	return sorted;

}


/**
 * Load a palette from the file.
 *
 * @param palette The palette to be filled with loaded colours
 * @param rle Whether or not the palette data is RLE-encoded
 */
void File::loadPalette (SDL_Color* palette, bool rle) {

	unsigned char* buffer;
	int count;

	if (rle) buffer = loadRLE(MAX_PALETTE_COLORS * 3);
	else buffer = loadBlock(MAX_PALETTE_COLORS * 3);

	for (count = 0; count < MAX_PALETTE_COLORS; count++) {

		// Palette entries are 6-bit
		// Shift them upwards to 8-bit, and fill in the lower 2 bits
		palette[count].r = (buffer[count * 3] << 2) + (buffer[count * 3] >> 4);
		palette[count].g = (buffer[(count * 3) + 1] << 2) + (buffer[(count * 3) + 1] >> 4);
		palette[count].b = (buffer[(count * 3) + 2] << 2) + (buffer[(count * 3) + 2] >> 4);

	}

	delete[] buffer;

}


PathMgr::PathMgr():
	paths(NULL), has_config(false), has_temp(false) {

};

PathMgr::~PathMgr() {
	delete paths;
};

bool PathMgr::add(char* newPath, int newPathType) {
#ifdef __WUP__
	if (!strlen(newPath)) {
		delete[] newPath;
		newPath = createString(wup_jazz_savedir());
	}
	if (newPath[strlen(newPath) - 1] != OJ_DIR_SEP) {
		char* tmp = createString(newPath, OJ_DIR_SEP_STR);
		delete[] newPath;
		newPath = tmp;
	}
	if (has_config) newPathType &= ~PATH_TYPE_CONFIG;
	if (has_temp) newPathType &= ~PATH_TYPE_TEMP;
	if (newPathType == PATH_TYPE_INVALID) { delete[] newPath; return false; }
	if (newPathType & PATH_TYPE_CONFIG) has_config = true;
	if (newPathType & PATH_TYPE_TEMP) has_temp = true;
	paths = new Path(paths, newPath, newPathType);
	return true;
#else

	// Check for CWD
	if(!strlen(newPath)) {
		delete[] newPath;

		char cwd[1024];
		if (getcwd(cwd, sizeof(cwd)) != NULL) {
			newPath = createString(cwd);
		} else {
			LOG_WARN("Could not get current working directory!");
			return false;
		}
	}

	// Append a directory separator if necessary
	if (newPath[strlen(newPath) - 1] != OJ_DIR_SEP) {
		char* tmp = createString(newPath, OJ_DIR_SEP_STR);
		delete[] newPath;
		newPath = tmp;
	}

	// all paths need to be readable
	if (access(newPath, R_OK) != 0) {
		LOG_TRACE("Path '%s' is not readable, ignoring!", newPath);
		delete[] newPath;
		return false;
	}

	// ignore, if already present
	if(has_config) newPathType &= ~PATH_TYPE_CONFIG;
	if(has_temp) newPathType &= ~PATH_TYPE_TEMP;

	// config and temp dir need to be writeable
	if ((newPathType & (PATH_TYPE_CONFIG|PATH_TYPE_TEMP)) > 0) {
		if (access(newPath, W_OK) != 0) {
			LOG_WARN("Path '%s' is not writeable, disabling!", newPath);

			newPathType &= ~PATH_TYPE_CONFIG;
			newPathType &= ~PATH_TYPE_TEMP;
		}
	}

	if(newPathType == PATH_TYPE_INVALID) {
		delete[] newPath;
		return false;
	}

	// we only need one directory for these
	if (newPathType & PATH_TYPE_CONFIG) has_config = true;
	if (newPathType & PATH_TYPE_TEMP) has_temp = true;

	// Finally add
	paths = new Path(paths, newPath, newPathType);

	return true;
#endif
}

const char *PathMgr::getTemp() {
	Path* path = gamePaths.paths;

	while (path) {

		// skip other paths
		if ((path->pathType & PATH_TYPE_TEMP) != PATH_TYPE_TEMP) {
			path = path->next;
			continue;
		}

		return path->path;

	}

	LOG_WARN("Could not find temp path");
	return "";
}

/**
 * Create a new directory path object.
 *
 * @param newNext Next path
 * @param newPath The new path
 */
Path::Path (Path* newNext, char* newPath, int newPathType) {

	char pathInfo[10] = {};
	if(newPathType & PATH_TYPE_SYSTEM) strcat(pathInfo, "S");
	if(newPathType & PATH_TYPE_CONFIG) strcat(pathInfo, "C");
	if(newPathType & PATH_TYPE_GAME) strcat(pathInfo, "G");
	if(newPathType & PATH_TYPE_TEMP) strcat(pathInfo, "T");
	if(newPathType & PATH_TYPE_ANY) strcat(pathInfo, "A");

	LOG_DEBUG("Adding '%s' to the path list [%s]", newPath, pathInfo);

	next = newNext;
	path = newPath;
	pathType = newPathType;

}


/**
 * Delete the directory path object.
 */
Path::~Path () {

	if (next) delete next;
	delete[] path;

}
