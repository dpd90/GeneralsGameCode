/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once

#include <deque>

#include "WWMath/vector3.h"
#include "Common/GameType.h"

struct VertexFormatXYZDUV1;
class TextureClass;
class DX8IndexBufferClass;
class DX8VertexBufferClass;
class WorldHeightMap;

class W3DScorchInterface
{
public:
	virtual ~W3DScorchInterface() {}

	virtual void allocateBuffers() = 0;
	virtual void freeBuffers() = 0;
	virtual void clearAllScorches() = 0;
	virtual void invalidateBuffers() = 0;
	virtual void invalidateTexture() = 0;
	virtual void addScorch(Vector3 location, Real radius, Scorches type) = 0;
	virtual void drawScorches(WorldHeightMap& map) = 0;
};

class W3DScorch : public W3DScorchInterface
{
public:
	W3DScorch(bool deduplicateScorches);
	virtual ~W3DScorch() override;

	virtual void allocateBuffers() override;    ///< allocate static buffers for drawing scorch marks.
	virtual void freeBuffers() override;    ///< frees up scorch buffers.
	virtual void clearAllScorches() override;
	virtual void invalidateBuffers() override;
	virtual void invalidateTexture() override;
	virtual void addScorch(Vector3 location, Real radius, Scorches type) override;
	virtual void drawScorches(WorldHeightMap& map) override;    ///< Draws the scorch mark polygons in m_vertexScorch.

private:
	typedef struct
	{
		Vector3 location;
		Real radius;
		Int scorchType;
	} TScorch;

	enum
	{
		MAX_SCORCH_VERTEX = 32768,
		MAX_SCORCH_INDEX = 65535,
		// GeneralsMod @bugfix Dimitar 14/12/2026: the limits above are per buffer, and a single buffer
		// can't grow (DX8IndexBufferClass takes its size as unsigned short). Each scorch is a grid of one
		// vertex per terrain cell, so big ones are expensive: the EMP blast's three scorches (radius 120 +
		// 2x 200) take ~25000 indices, so only ~2.6 blasts fit in one buffer. The buffer is filled newest
		// first, so the oldest blast's scorches vanished when a new one landed. Now up to this many
		// buffers are filled one after another and drawn with one call each. Buffers past the first are
		// only created once the scorches actually need them (~0.9 MB each).
		SCORCH_BUFFER_CHUNKS = 4,
		MAX_SCORCH_MARKS = 500,
		// GeneralsMod @feature Dimitar 13/09/2026: bumped from a 3x3/9-cell atlas to a 4x4/16-cell one
		// for a higher-resolution ScorchTexture (see GlobalData::m_scorchTexture). If you change this,
		// SCORCH_COUNT in GameType.h's Scorches enum must be updated to match, and the packing
		// constants in W3DScorch.cpp (SCORCH_TEXTURE_SIZE_PIXELS / SCORCH_TEXTURE_GAP_PIXELS) must stay
		// consistent with whatever pixel size and grid the actual texture is authored at.
		SCORCH_MARKS_IN_TEXTURE = 16,
		SCORCH_PER_ROW = 4,
	};

	enum WriteScorchResult
	{
		SCORCH_WRITTEN,
		SCORCH_SKIPPED,
		SCORCH_BUFFER_FULL,
	};

	Bool isDuplicate(const TScorch& scorch) const;
	void updateScorches(WorldHeightMap& map);    ///< Update m_vertexScorch and m_indexScorch so all scorches will be drawn.
	void allocateChunk(Int chunk);
	WriteScorchResult writeScorchToBuffer(const TScorch& scorch, WorldHeightMap& map, UnsignedInt diffuse,
	                                      VertexFormatXYZDUV1* curVb, UnsignedShort* curIb);

	DX8VertexBufferClass* m_vertexScorch[SCORCH_BUFFER_CHUNKS];    ///< Scorch vertex buffers (GeneralsMod: several, see SCORCH_BUFFER_CHUNKS).
	DX8IndexBufferClass* m_indexScorch[SCORCH_BUFFER_CHUNKS];    ///< indices defining a triangles for the scorch drawing.
	Int m_chunkNumVertices[SCORCH_BUFFER_CHUNKS];    ///< vertices written to each buffer.
	Int m_chunkNumIndices[SCORCH_BUFFER_CHUNKS];    ///< indices written to each buffer.
	TextureClass* m_scorchTexture;    ///< Scorch mark texture
	Int m_curNumScorchVertices;    ///< number of vertices used in the buffer being written.
	Int m_curNumScorchIndices;    ///< number of indices used in the buffer being written.
	std::deque<TScorch> m_scorches;
	Bool m_needBufferRecompute;
	Bool m_deduplicateScorches;
};

class W3DScorchDummy : public W3DScorchInterface
{
public:
	virtual void allocateBuffers() override {}
	virtual void freeBuffers() override {}
	virtual void clearAllScorches() override {}
	virtual void invalidateBuffers() override {}
	virtual void invalidateTexture() override {}
	virtual void addScorch(Vector3, Real, Scorches) override {}
	virtual void drawScorches(WorldHeightMap&) override {}
};
