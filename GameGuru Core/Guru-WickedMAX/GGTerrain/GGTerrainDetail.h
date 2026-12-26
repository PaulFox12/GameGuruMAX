#pragma once
// GG: fine sculpting (#294). The sculpt map is one 4096 x 4096 grid over the whole editable area, 76.9 units (2 m) a point on
// an 8 km map: nothing smaller can be sculpted. This is a second layer on top of it, 10 units (25 cm) a point, held only in
// the tiles something was sculpted in: a height above or below the ground the 2 m map gives, added wherever that ground's
// height is worked out (GGTerrain's CalculateHeightWithHeightmap), so the drawn ground, collision, the navmesh and Lua all
// read it. No tile, no cost and nothing changed.
//
// A tile is 88 x 88 points, 880 units: 11 of the DX12 build's drawn 80-unit cells, six to a drawn chunk, its edges on the
// chunk's. A point on a tile's low edge is the next tile's too, so giving one a height makes the tiles beside it (empty ones):
// the ground is whole across every edge.
//
// The file (detail.hgt in the level, only when there is any detail), little endian: uint32 'GGDT', uint32 version 1, float
// step (10), uint32 points a side (88), uint32 tiles, then each tile: int32 tx, int32 tz, int16 h[88 * 88] in fiftieths of a
// unit, rows along x, the first row the lowest z; the point (ix, iz) of tile (tx, tz) is at world x = (tx * 88 + ix) * 10,
// z = (tz * 88 + iz) * 10. A tool may write one directly.

#include <algorithm>
#include <atomic>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <utility>
#include <vector>

#define GGDETAIL_STEP 10.0f
#define GGDETAIL_POINTS 88
#define GGDETAIL_SIZE 880.0f
#define GGDETAIL_GRID 768 // tiles a side round the origin, 337,920 units each way
#define GGDETAIL_UNIT 0.02f // a file height's step
#define GGDETAIL_MAX 640.0f // the most it adds or takes away

struct GGDetailTile
{
	int tx = 0, tz = 0;
	uint32_t version = 1; // up each change (the drawn patch is made again)
	uint32_t record = 0; // the stroke that has kept a copy of it
	float h[ GGDETAIL_POINTS * GGDETAIL_POINTS ] = {};
};

// the ground's own height under the layer, and whether a point may be changed (baked roads kept): the terrain's, given to the brush
typedef float (*GGDetailBaseFn)( float x, float z );
typedef bool (*GGDetailKeptFn)( float x, float z );

enum
{
	GGDETAIL_RAISE = 1,
	GGDETAIL_LOWER,
	GGDETAIL_LEVEL, // toward one height
	GGDETAIL_SMOOTH,
	GGDETAIL_NOISE,
	GGDETAIL_CLEAR, // back to the 2 m ground
};

class GGTerrainDetail
{
public:
	int Count() const { return m_iCount.load( std::memory_order_relaxed ); }
	uint32_t Version() const { return m_uVersion; }
	uint32_t Shape() const { return m_uShape; } // up each time a tile is made or all are let go
	const std::vector<GGDetailTile*>& Tiles() const { return m_Tiles; }

	const GGDetailTile* Tile( int tx, int tz ) const
	{
		const int gx = tx + GGDETAIL_GRID / 2, gz = tz + GGDETAIL_GRID / 2;
		if ( gx < 0 || gz < 0 || gx >= GGDETAIL_GRID || gz >= GGDETAIL_GRID || !m_pGrid ) return nullptr;
		return m_pGrid[ gz * GGDETAIL_GRID + gx ].load( std::memory_order_acquire );
	}
	static int TileOf( int i ) { return i >= 0 ? i / GGDETAIL_POINTS : -((-i + GGDETAIL_POINTS - 1) / GGDETAIL_POINTS); }

	// a point's height
	float Point( int ix, int iz ) const
	{
		const int tx = TileOf( ix ), tz = TileOf( iz );
		const GGDetailTile* p = Tile( tx, tz );
		return p ? p->h[ (iz - tz * GGDETAIL_POINTS) * GGDETAIL_POINTS + ix - tx * GGDETAIL_POINTS ] : 0.0f;
	}

	// the layer's height anywhere: between the four points round it. Read by the terrain's worker threads as well
	float At( float x, float z ) const
	{
		if ( Count() == 0 ) return 0.0f;
		const float gx = x / GGDETAIL_STEP, gz = z / GGDETAIL_STEP;
		const float limit = (float)(GGDETAIL_GRID / 2 * GGDETAIL_POINTS - 2);
		if ( !(gx > -limit && gx < limit && gz > -limit && gz < limit) ) return 0.0f;
		const int ix = (int)floorf( gx ), iz = (int)floorf( gz );
		const float fx = gx - ix, fz = gz - iz;
		const int tx = TileOf( ix ), tz = TileOf( iz );
		const int px = ix - tx * GGDETAIL_POINTS, pz = iz - tz * GGDETAIL_POINTS;
		float a, b, c, d;
		if ( px < GGDETAIL_POINTS - 1 && pz < GGDETAIL_POINTS - 1 )
		{
			const GGDetailTile* p = Tile( tx, tz );
			if ( !p ) return 0.0f;
			const float* h = p->h + pz * GGDETAIL_POINTS + px;
			a = h[ 0 ]; b = h[ 1 ]; c = h[ GGDETAIL_POINTS ]; d = h[ GGDETAIL_POINTS + 1 ];
		}
		else
		{
			a = Point( ix, iz ); b = Point( ix + 1, iz ); c = Point( ix, iz + 1 ); d = Point( ix + 1, iz + 1 );
		}
		const float low = a + (b - a) * fx, high = c + (d - c) * fx;
		return low + (high - low) * fz;
	}

	void Set( int ix, int iz, float v )
	{
		if ( !(v == v) ) return;
		v = (std::min)( GGDETAIL_MAX, (std::max)( -GGDETAIL_MAX, v ) );
		const int tx = TileOf( ix ), tz = TileOf( iz );
		GGDetailTile* p = Make( tx, tz, v != 0 );
		if ( !p ) return;
		const int px = ix - tx * GGDETAIL_POINTS, pz = iz - tz * GGDETAIL_POINTS;
		float& h = p->h[ pz * GGDETAIL_POINTS + px ];
		if ( h == v ) return;
		Keep( p );
		h = v;
		p->version++;
		m_uVersion++;
		// a tile's low edges are the far edges of the tiles before it: those there too, and drawn again with this one
		GGDetailTile* pBeside[ 3 ] = { px == 0 ? Make( tx - 1, tz, v != 0 ) : nullptr, pz == 0 ? Make( tx, tz - 1, v != 0 ) : nullptr, px == 0 && pz == 0 ? Make( tx - 1, tz - 1, v != 0 ) : nullptr };
		for ( GGDetailTile* q : pBeside ) if ( q ) q->version++;
	}

	// the brush at x, z: amount is what the middle moves by in one step (units; for LEVEL and SMOOTH and CLEAR the share of the
	// way there, 0 to 1), eased to nothing at the radius; level is LEVEL's height. Returns whether anything changed
	bool Brush( int iMode, float x, float z, float fRadius, float fAmount, float fLevel, GGDetailBaseFn pfnBase, GGDetailKeptFn pfnKept )
	{
		if ( !(fRadius > 0) || fRadius > 40000.0f ) return false;
		const int x0 = (int)ceilf( (x - fRadius) / GGDETAIL_STEP ), x1 = (int)floorf( (x + fRadius) / GGDETAIL_STEP );
		const int z0 = (int)ceilf( (z - fRadius) / GGDETAIL_STEP ), z1 = (int)floorf( (z + fRadius) / GGDETAIL_STEP );
		if ( x1 < x0 || z1 < z0 ) return false;
		const uint32_t uBefore = m_uVersion;
		const int w = x1 - x0 + 1, d = z1 - z0 + 1;
		std::vector<float> ground; // SMOOTH's: the whole ground's heights, two points past the brush each way
		const int pad = 2, gw = w + pad * 2, gd = d + pad * 2;
		if ( iMode == GGDETAIL_SMOOTH && pfnBase )
		{
			ground.resize( (size_t)gw * gd );
			for ( int j = 0; j < gd; j++ )
				for ( int i = 0; i < gw; i++ )
				{
					const int ix = x0 - pad + i, iz = z0 - pad + j;
					ground[ (size_t)j * gw + i ] = pfnBase( ix * GGDETAIL_STEP, iz * GGDETAIL_STEP ) + Point( ix, iz );
				}
		}
		for ( int j = 0; j < d; j++ )
		{
			for ( int i = 0; i < w; i++ )
			{
				const int ix = x0 + i, iz = z0 + j;
				const float wx = ix * GGDETAIL_STEP, wz = iz * GGDETAIL_STEP;
				const float r2 = ((wx - x) * (wx - x) + (wz - z) * (wz - z)) / (fRadius * fRadius);
				if ( r2 >= 1 ) continue;
				if ( pfnKept && pfnKept( wx, wz ) ) continue;
				const float ease = (1 - r2) * (1 - r2);
				const float now = Point( ix, iz );
				float to = now;
				switch ( iMode )
				{
					case GGDETAIL_RAISE: to = now + fAmount * ease; break;
					case GGDETAIL_LOWER: to = now - fAmount * ease; break;
					case GGDETAIL_LEVEL: if ( pfnBase ) to = now + (fLevel - pfnBase( wx, wz ) - now) * (std::min)( 1.0f, fAmount * ease ); break;
					case GGDETAIL_CLEAR: to = now * (1 - (std::min)( 1.0f, fAmount * ease )); if ( fabsf( to ) < GGDETAIL_UNIT * 0.5f ) to = 0; break;
					case GGDETAIL_NOISE: to = now + (Hash( ix, iz, m_uNoise ) * 2 - 1) * fAmount * ease; break;
					case GGDETAIL_SMOOTH:
						if ( pfnBase )
						{
							float sum = 0, all = 0;
							static const float k[ 5 ] = { 1, 4, 6, 4, 1 };
							for ( int b = -2; b <= 2; b++ )
								for ( int a = -2; a <= 2; a++ ) { const float q = k[ a + 2 ] * k[ b + 2 ]; sum += q * ground[ (size_t)(j + pad + b) * gw + i + pad + a ]; all += q; }
							const float here = ground[ (size_t)(j + pad) * gw + i + pad ];
							to = now + (sum / all - here) * (std::min)( 1.0f, fAmount * ease );
						}
						break;
				}
				if ( to != now ) Set( ix, iz, to );
			}
		}
		if ( iMode == GGDETAIL_NOISE ) m_uNoise++;
		return m_uVersion != uBefore;
	}

	// a stroke for the undo list: from here each tile is kept as it was before its first change; EndRecord gives them
	void BeginRecord() { m_bRecord = true; m_uRecord++; m_Record.clear(); }
	bool Recording() const { return m_bRecord; }
	std::vector<GGDetailTile> EndRecord() { m_bRecord = false; return std::move( m_Record ); }

	// the tiles given put in place of what is there, which is given back in them: undo, and with the same tiles again, redo
	void Swap( std::vector<GGDetailTile>& tiles )
	{
		for ( GGDetailTile& t : tiles )
		{
			GGDetailTile* p = Make( t.tx, t.tz, true );
			if ( !p ) continue;
			for ( int i = 0; i < GGDETAIL_POINTS * GGDETAIL_POINTS; i++ ) std::swap( p->h[ i ], t.h[ i ] );
			for ( int dz = -1; dz <= 0; dz++ ) for ( int dx = -1; dx <= 0; dx++ ) if ( GGDetailTile* q = Make( t.tx + dx, t.tz + dz, false ) ) q->version++;
			m_uVersion++;
		}
	}

	// nothing left: another level, or none. The tiles are only put aside: a worker thread may be reading one now
	void Clear()
	{
		for ( GGDetailTile* p : m_Gone ) delete p;
		m_Gone.clear();
		if ( m_Tiles.empty() ) return;
		m_iCount.store( 0 );
		for ( GGDetailTile* p : m_Tiles )
		{
			Slot( p->tx, p->tz )->store( nullptr, std::memory_order_release );
			m_Gone.push_back( p );
		}
		m_Tiles.clear();
		m_uVersion++;
		m_uShape++;
		m_bRecord = false;
		m_Record.clear();
	}

	// the tiles with anything in them, as the file holds them (empty: nothing to save)
	std::vector<uint8_t> Write() const
	{
		std::vector<uint8_t> out;
		uint32_t n = 0;
		auto put = [ &out ]( const void* p, size_t bytes ) { const uint8_t* b = (const uint8_t*)p; out.insert( out.end(), b, b + bytes ); };
		const uint32_t head[ 2 ] = { MAGIC, 1 };
		const float step = GGDETAIL_STEP;
		const uint32_t points = GGDETAIL_POINTS;
		put( head, 8 ); put( &step, 4 ); put( &points, 4 ); put( &n, 4 );
		std::vector<int16_t> row( GGDETAIL_POINTS * GGDETAIL_POINTS );
		for ( const GGDetailTile* p : m_Tiles )
		{
			bool bAny = false;
			for ( size_t i = 0; i < row.size(); i++ ) { row[ i ] = (int16_t)lroundf( p->h[ i ] / GGDETAIL_UNIT ); bAny |= row[ i ] != 0; }
			if ( !bAny ) continue;
			const int32_t at[ 2 ] = { p->tx, p->tz };
			put( at, 8 ); put( row.data(), row.size() * 2 );
			n++;
		}
		if ( n == 0 ) return {};
		memcpy( &out[ 16 ], &n, 4 );
		return out;
	}

	bool Read( const uint8_t* pData, size_t bytes )
	{
		Clear();
		if ( bytes < 20 ) return false;
		uint32_t head[ 2 ], points, n;
		float step;
		memcpy( head, pData, 8 ); memcpy( &step, pData + 8, 4 ); memcpy( &points, pData + 12, 4 ); memcpy( &n, pData + 16, 4 );
		if ( head[ 0 ] != MAGIC || head[ 1 ] != 1 || step != GGDETAIL_STEP || points != GGDETAIL_POINTS ) return false;
		const size_t each = 8 + (size_t)GGDETAIL_POINTS * GGDETAIL_POINTS * 2;
		if ( (bytes - 20) / each < n ) return false;
		std::vector<int16_t> row( GGDETAIL_POINTS * GGDETAIL_POINTS );
		const uint8_t* p = pData + 20;
		for ( uint32_t k = 0; k < n; k++, p += each )
		{
			int32_t at[ 2 ];
			memcpy( at, p, 8 ); memcpy( row.data(), p + 8, row.size() * 2 );
			GGDetailTile* pTile = Make( at[ 0 ], at[ 1 ], true );
			if ( !pTile ) continue;
			bool bLowX = false, bLowZ = false;
			for ( size_t i = 0; i < row.size(); i++ )
			{
				pTile->h[ i ] = (std::min)( GGDETAIL_MAX, (std::max)( -GGDETAIL_MAX, row[ i ] * GGDETAIL_UNIT ) );
				if ( row[ i ] != 0 ) { bLowX |= i % GGDETAIL_POINTS == 0; bLowZ |= i < GGDETAIL_POINTS; }
			}
			if ( bLowX ) Make( at[ 0 ] - 1, at[ 1 ], true );
			if ( bLowZ ) Make( at[ 0 ], at[ 1 ] - 1, true );
			if ( bLowX && bLowZ ) Make( at[ 0 ] - 1, at[ 1 ] - 1, true );
		}
		m_uVersion++;
		return true;
	}

	// a hash of the tiles touching a rectangle mixed into h, which is left alone where there are none (the navmesh's fingerprint)
	void Fingerprint( uint64_t& h, float minX, float minZ, float maxX, float maxZ ) const
	{
		if ( Count() == 0 ) return;
		const int half = GGDETAIL_GRID / 2;
		auto tile = [ half ]( float v ) { return (int)(std::min)( (float)(half - 1), (std::max)( (float)-half, floorf( v / GGDETAIL_SIZE ) ) ); };
		for ( int tz = tile( minZ - GGDETAIL_STEP ); tz <= tile( maxZ + GGDETAIL_STEP ); tz++ )
			for ( int tx = tile( minX - GGDETAIL_STEP ); tx <= tile( maxX + GGDETAIL_STEP ); tx++ )
			{
				const GGDetailTile* p = Tile( tx, tz );
				if ( !p ) continue;
				bool bAny = false;
				for ( float v : p->h ) if ( v != 0 ) { bAny = true; break; }
				if ( !bAny ) continue;
				const int32_t at[ 2 ] = { tx, tz };
				Mix( h, at, sizeof(at) );
				Mix( h, p->h, sizeof(p->h) );
			}
	}

private:
	static const uint32_t MAGIC = 0x54444747; // 'GGDT'
	std::atomic<GGDetailTile*>* m_pGrid = nullptr; // made with the first tile
	std::vector<GGDetailTile*> m_Tiles, m_Gone;
	std::atomic<int> m_iCount{ 0 };
	uint32_t m_uVersion = 0, m_uNoise = 1, m_uShape = 0, m_uRecord = 0;
	bool m_bRecord = false;
	std::vector<GGDetailTile> m_Record;

	void Keep( GGDetailTile* p )
	{
		if ( !m_bRecord || p->record == m_uRecord ) return;
		p->record = m_uRecord;
		m_Record.push_back( *p );
	}

	std::atomic<GGDetailTile*>* Slot( int tx, int tz )
	{
		const int gx = tx + GGDETAIL_GRID / 2, gz = tz + GGDETAIL_GRID / 2;
		if ( gx < 0 || gz < 0 || gx >= GGDETAIL_GRID || gz >= GGDETAIL_GRID ) return nullptr;
		if ( !m_pGrid )
		{
			std::atomic<GGDetailTile*>* pGrid = new std::atomic<GGDetailTile*>[ GGDETAIL_GRID * GGDETAIL_GRID ];
			for ( int i = 0; i < GGDETAIL_GRID * GGDETAIL_GRID; i++ ) pGrid[ i ].store( nullptr, std::memory_order_relaxed );
			std::atomic_thread_fence( std::memory_order_release );
			m_pGrid = pGrid;
		}
		return &m_pGrid[ gz * GGDETAIL_GRID + gx ];
	}
	GGDetailTile* Make( int tx, int tz, bool bCreate )
	{
		std::atomic<GGDetailTile*>* pSlot = bCreate || m_pGrid ? Slot( tx, tz ) : nullptr;
		if ( !pSlot ) return nullptr;
		GGDetailTile* p = pSlot->load( std::memory_order_acquire );
		if ( p || !bCreate ) return p;
		p = new GGDetailTile;
		p->tx = tx; p->tz = tz;
		m_Tiles.push_back( p );
		pSlot->store( p, std::memory_order_release );
		m_iCount.store( (int)m_Tiles.size() );
		m_uVersion++;
		m_uShape++;
		// the tiles round it meet it now, not the ground
		for ( int dz = -1; dz <= 1; dz++ ) for ( int dx = -1; dx <= 1; dx++ ) if ( dx || dz ) if ( GGDetailTile* q = Make( tx + dx, tz + dz, false ) ) q->version++;
		return p;
	}
	static float Hash( int x, int z, uint32_t seed )
	{
		uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)z * 19349663u ^ seed * 83492791u;
		h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
		return (h & 0xFFFFFF) / 16777216.0f;
	}
	static void Mix( uint64_t& h, const void* pData, size_t bytes )
	{
		const uint32_t* p = (const uint32_t*)pData;
		for ( size_t i = 0; i < bytes / 4; i++ ) { h ^= p[ i ]; h *= 0x100000001b3ULL; }
	}
};
