// Mockup tool, not part of the DLL: runs the DLL's own src/ui/brandtint.cpp over raw BGRA pixels.
//   tint_tool tint <in.bgra> <width> <height> <RRGGBB> <out.bgra>
//   tint_tool mask <in.bgra> <width> <height> <out.bgra>   (the weight of each pixel as grey, alpha kept)
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "ui/brandtint.h"

int main(int argc, char **argv)
{
	const bool mask = argc == 6 && std::string(argv[1]) == "mask" ? true : false;
	if (!(argc == 7 && std::string(argv[1]) == "tint") && !(argc == 6 && std::string(argv[1]) == "mask")) {
		fprintf(stderr, "usage: tint_tool tint in.bgra w h RRGGBB out.bgra | tint_tool mask in.bgra w h out.bgra\n");
		return 2;
	}
	ui::Picture pic;
	pic.w = atoi(argv[3]);
	pic.h = atoi(argv[4]);
	pic.px.resize(static_cast<size_t>(pic.w) * pic.h);
	FILE *in = fopen(argv[2], "rb");
	if (!in || fread(pic.px.data(), 4, pic.px.size(), in) != pic.px.size()) return 1;
	fclose(in);
	if (mask) {
		for (uint32_t &px : pic.px) {
			const uint32_t g = static_cast<uint32_t>(ui::BrandRedWeight((px >> 16) & 0xff, (px >> 8) & 0xff, px & 0xff) * 255.0f + 0.5f);
			px = (px & 0xff000000u) | g << 16 | g << 8 | g;
		}
	}
	else {
		ui::TintBrandArt(pic, static_cast<uint32_t>(strtoul(argv[5], nullptr, 16)));
	}
	FILE *out = fopen(argv[mask ? 5 : 6], "wb");
	if (!out || fwrite(pic.px.data(), 4, pic.px.size(), out) != pic.px.size()) return 1;
	fclose(out);
	return 0;
}
