// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/leaguemapthumb.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

#include "core/guard.h"
#include "ui/loading.h"
#include "ui/uikit.h"

namespace {

using Key = std::pair<std::string, int>;
using Pixels = std::shared_ptr<const std::vector<uint32_t>>;

std::mutex g_lock;
std::vector<MapShape> (*g_source)(const std::string &type) = nullptr;
// A picture is null while it waits in the queue or is being drawn.
std::map<Key, Pixels> g_done;
std::deque<Key> g_queue;
bool g_working = false;
// The dots of all the pictures in g_done.
size_t g_dots = 0;

void Work()
{
	for (;;) {
		Key key;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			if (g_queue.empty()) {
				g_working = false;
				return;
			}
			key = g_queue.front();
			g_queue.pop_front();
		}
		Pixels made = std::make_shared<const std::vector<uint32_t>>(LeagueMapThumbPixels(key.first, key.second));
		std::lock_guard<std::mutex> lock(g_lock);
		g_dots += made->size();
		g_done[key] = std::move(made);
	}
}

// The picture, or null after asking for it: ahead of the others when it is on screen.
Pixels Ask(const Key &key, bool shown)
{
	std::lock_guard<std::mutex> lock(g_lock);
	const auto found = g_done.find(key);
	if (found != g_done.end()) {
		const auto waiting = found->second || !shown ? g_queue.end() : std::find(g_queue.begin(), g_queue.end(), key);
		if (waiting != g_queue.end()) {
			g_queue.erase(waiting);
			g_queue.push_front(key);
		}
		return found->second;
	}
	// Room for every type of the game and of a large mod in the room at the largest size, some 50 MB.
	if (g_dots > 12u * 1024 * 1024 && g_queue.empty() && !g_working) {
		g_done.clear();
		g_dots = 0;
	}
	g_done[key] = nullptr;
	if (shown) g_queue.push_front(key);
	else g_queue.push_back(key);
	if (!g_working) {
		g_working = true;
		SafeThread([] { Work(); }).detach();
	}
	return nullptr;
}

// A dot of the screen each, up to 640 a side.
int DotsOf(const ui::Painter &p, int size)
{
	return std::max(8, std::min(640, p.S(size)));
}

}

void LeagueMapThumbSetSource(std::vector<MapShape> (*source)(const std::string &type))
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_source = source;
	g_done.clear();
	g_dots = 0;
	g_queue.clear();
}

std::vector<uint32_t> LeagueMapThumbPixels(const std::string &type, int px)
{
	std::vector<uint32_t> out;
	std::vector<MapShape> (*source)(const std::string &) = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		source = g_source;
	}
	if (!source || px <= 0 || px > 1024) return out;
	std::vector<MapShape> shapes = type.empty() ? std::vector<MapShape>() : source(type);
	if (shapes.empty() && type != "randommap") shapes = source("randommap");
	if (shapes.size() < 4) return shapes.empty() ? out : MapShapeDraw(shapes.front(), px);
	// Four in one, a dark line between them.
	out.assign(static_cast<size_t>(px) * px, 0xff121110u);
	const int gap = std::max(1, px / 100), side = (px - gap) / 2;
	for (int i = 0; i < 4; i++) {
		const std::vector<uint32_t> one = MapShapeDraw(shapes[i], side);
		const int left = i % 2 ? px - side : 0, top = i / 2 ? px - side : 0;
		if (one.empty()) continue;
		for (int y = 0; y < side; y++) std::copy_n(one.begin() + static_cast<ptrdiff_t>(y) * side, side, out.begin() + static_cast<ptrdiff_t>(top + y) * px + left);
	}
	return out;
}

void PaintLeagueMapThumb(ui::Painter &p, int x, int y, int size, const std::string &type)
{
	const int px = DotsOf(p, size);
	const Pixels made = Ask({type, px}, true);
	if (made && !made->empty()) p.Image(x, y, size, size, made->data(), px, px);
	else if (!made) ui::PaintLoading(p, x, y, size, size);
	else {
		p.Fill(x, y, size, size, ui::pal::bg);
		p.Diamond(x + size / 2, y + size / 2, std::max(4, size / 12), ui::pal::caption);
	}
	p.Frame(x, y, size, size, ui::pal::lineStrong);
}

void LeagueMapThumbWanted(const ui::Painter &p, int size, const std::string &type)
{
	if (!type.empty()) Ask({type, DotsOf(p, size)}, false);
}
