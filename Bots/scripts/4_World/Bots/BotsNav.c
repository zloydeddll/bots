// The walk map of a camp: built once (when the camp is made / moved, a few seconds spread over many frames),
// kept in a file. The navmesh knows the ground; this map knows what stands on it: decks, bridges, platforms,
// ramps of planks, towers. A node is a place to stand (1 m cells, one node per floor of a cell); a link joins
// neighbouring nodes a man can step between (up to 0.9 m) or climb (0.9-2.7 m, vanilla climb). The nodes on the
// ground next to such a floor are its entries (from there on the navmesh). In a fight the bots look their way up
// / down in this map: no rays then.

class BotsNavGrid
{
	static const int VERSION = 2;
	static const float STEP_MAX = 0.9;
	static const float CLIMB_MAX = 2.7;
	static const int COLS_PER_CALL = 150;
	static const int NODES_PER_CALL = 40;
	static const int CALL_MS = 30;
	static const string DIR = "$profile:Bots/nav";

	int CampId;
	vector Center;
	int R;                                       // cells (1 m) from the centre
	int W;                                       // 2R+1
	bool Ready;
	bool Busy;
	int RetryAt;
	protected int m_EmptyScans;

	ref array<int> m_IX = new array<int>();      // cell of a node (from the centre)
	ref array<int> m_IZ = new array<int>();
	ref array<float> m_Y = new array<float>();   // its floor height
	ref array<bool> m_Ground = new array<bool>();
	ref array<ref array<int>> m_Adj = new array<ref array<int>>();   // links: node index, -(index+1) = a climb
	ref map<int, ref array<int>> m_Cols = new map<int, ref array<int>>();
	ref map<int, int> m_GroundAt = new map<int, int>();

	protected int m_Next;
	protected int m_Stage;
	protected int m_Floors;                      // nodes of the floors (before the ground entries were added)

	void BotsNavGrid(int campId, vector centre, float radius)
	{
		CampId = campId;
		Center = centre;
		R = Math.Round(Math.Clamp(radius, 20, 150));
		W = R * 2 + 1;
	}

	string FilePath()
	{
		return DIR + "/camp_" + CampId + ".txt";
	}

	// ---------------------------------------------------------------- building

	bool LoadSaved()
	{
		if (Ready)
			return true;
		if (!NavLoad())
			return false;
		Ready = true;
		Print("[Bots] walk map of camp " + CampId + " loaded: " + m_Y.Count() + " places");
		return true;
	}

	void NavStart()
	{
		if (LoadSaved())
			return;
		Busy = true;
		m_Stage = 0;
		m_Next = 0;
		Print("[Bots] walk map of camp " + CampId + ": building (" + W + "x" + W + " m)...");
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).CallLater(NavStep, CALL_MS, true);
	}

	void NavStop()
	{
		GetGame().GetCallQueue(CALL_CATEGORY_SYSTEM).Remove(NavStep);
		Busy = false;
	}

	protected void NavStep()
	{
		if (m_Stage == 0)
		{
			int total = W * W;
			int end = Math.Min(m_Next + COLS_PER_CALL, total);
			for (int c = m_Next; c < end; c++)
			{
				int ix = c / W - R;
				int iz = c - (c / W) * W - R;
				if (ix * ix + iz * iz <= R * R)
					ScanColumn(ix, iz);
			}
			m_Next = end;
			if (m_Next >= total)
			{
				m_Stage = 1;
				m_Next = 0;
				m_Floors = m_Y.Count();
				if (m_Floors == 0)
				{
					NavStop();
					m_EmptyScans++;
					int delay = 30000;
					if (m_EmptyScans > 1)
						delay = 180000;
					RetryAt = GetGame().GetTime() + delay;
					Print("[Bots] walk map of camp " + CampId + ": no floor geometry yet; will retry with a player nearby");
				}
			}
			return;
		}
		if (m_Stage == 1)
		{
			int last = Math.Min(m_Next + NODES_PER_CALL, m_Floors);
			for (int n = m_Next; n < last; n++)
				LinkNode(n);
			m_Next = last;
			if (m_Next >= m_Floors)
			{
				NavStop();
				Ready = true;
				NavSave();
				Print("[Bots] walk map of camp " + CampId + " built: " + m_Floors + " floor places, " + (m_Y.Count() - m_Floors) + " entries from the ground");
			}
		}
	}

	int NavKey(int ix, int iz)
	{
		return (ix + R) * W + iz + R;
	}

	vector NodePos(int i)
	{
		return Vector(Center[0] + m_IX[i], m_Y[i], Center[2] + m_IZ[i]);
	}

	protected int AddNode(int ix, int iz, float y, bool ground)
	{
		int i = m_Y.Count();
		m_IX.Insert(ix);
		m_IZ.Insert(iz);
		m_Y.Insert(y);
		m_Ground.Insert(ground);
		m_Adj.Insert(new array<int>());
		int key = NavKey(ix, iz);
		array<int> col;
		if (!m_Cols.Find(key, col))
		{
			col = new array<int>();
			m_Cols.Set(key, col);
		}
		col.Insert(i);
		return i;
	}

	// the floors of a cell from above: every surface (not the ground, a tree, a person) with room to stand on it
	protected void ScanColumn(int ix, int iz)
	{
		float x = Center[0] + ix;
		float z = Center[2] + iz;
		float ground = GetGame().SurfaceY(x, z);
		float top = Math.Max(ground, Center[1]) + 24;
		float bottom = ground + 0.4;
		for (int k = 0; k < 6 && top > bottom; k++)
		{
			vector from = Vector(x, top, z);
			vector to = Vector(x, bottom, z);
			vector contact;
			vector contactDir;
			int component;
			set<Object> hits = new set<Object>();
			if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, null, false, false, ObjIntersectGeom, 0.0))
				return;
			if (hits.Count() == 0)
				return;                              // the ground itself
			if (NavSolid(hits) && NavHeadroom(contact))
				AddNode(ix, iz, contact[1], false);
			top = contact[1] - 0.25;                 // on down: a floor below this one
		}
	}

	protected bool NavSolid(set<Object> hits)
	{
		for (int i = 0; i < hits.Count(); i++)
		{
			Object o = hits.Get(i);
			if (!o || o.IsMan() || DayZCreature.Cast(o) || o.IsTree() || o.IsBush())
				continue;
			if (o.IsInherited(ItemBase) || o.IsTransport())
				continue;
			return true;
		}
		return false;
	}

	// nothing solid from the floor up to a man's height
	protected bool NavHeadroom(vector at)
	{
		vector from = at + Vector(0, 0.1, 0);
		vector to = at + Vector(0, 1.7, 0);
		return !NavBlocked(from, to);
	}

	protected bool NavBlocked(vector from, vector to)
	{
		vector contact;
		vector contactDir;
		int component;
		set<Object> hits = new set<Object>();
		if (!DayZPhysics.RaycastRV(from, to, contact, contactDir, component, hits, null, null, false, false, ObjIntersectGeom, 0.0))
			return false;
		if (hits.Count() == 0)
			return true;                             // the ground
		return NavSolid(hits);
	}

	protected void NavJoin(int a, int b, bool climb)
	{
		int ta = b;
		int tb = a;
		if (climb)
		{
			ta = -(b + 1);
			tb = -(a + 1);
		}
		m_Adj[a].Insert(ta);
		m_Adj[b].Insert(tb);
	}

	// the links of a floor node to its four neighbour cells: other floors, and the ground there (an entry)
	protected void LinkNode(int i)
	{
		vector here = NodePos(i);
		for (int d = 0; d < 4; d++)
		{
			int nx = m_IX[i];
			int nz = m_IZ[i];
			if (d == 0)
				nx++;
			else if (d == 1)
				nx--;
			else if (d == 2)
				nz++;
			else
				nz--;
			if (nx * nx + nz * nz > R * R)
				continue;
			array<int> col;
			if (m_Cols.Find(NavKey(nx, nz), col))
			{
				foreach (int j : col)
				{
					if (j <= i || m_Ground[j])
						continue;                    // each pair once
					TryLink(i, j);
				}
			}
			// the ground of that cell: a way off / onto this floor
			float gx = Center[0] + nx;
			float gz = Center[2] + nz;
			float gy = GetGame().SurfaceY(gx, gz);
			float drop = here[1] - gy;
			if (drop > CLIMB_MAX || drop < -STEP_MAX)
				continue;
			vector groundPt = Vector(gx, gy, gz);
			if (!NavHeadroom(groundPt))
				continue;                            // under a deck: no entry there
			int gk = NavKey(nx, nz);
			int g;
			if (!m_GroundAt.Find(gk, g))
			{
				g = AddNode(nx, nz, gy, true);
				m_GroundAt.Set(gk, g);
			}
			TryLink(i, g);
		}
	}

	protected void TryLink(int a, int b)
	{
		vector pa = NodePos(a);
		vector pb = NodePos(b);
		float dy = pb[1] - pa[1];
		float ady = Math.AbsFloat(dy);
		if (ady > CLIMB_MAX)
			return;
		if (ady <= STEP_MAX)
		{
			// a step: nothing (a wall, a railing) between at chest height
			if (NavBlocked(pa + Vector(0, 0.55, 0), pb + Vector(0, 0.55, 0)))
				return;
			if (NavBlocked(pa + Vector(0, 1.3, 0), pb + Vector(0, 1.3, 0)))
				return;
			NavJoin(a, b, false);
			return;
		}
		// a climb: from the lower one up over the edge of the higher one (no railing on that edge)
		vector upper = pa;
		vector lower = pb;
		if (dy > 0)
		{
			upper = pb;
			lower = pa;
		}
		vector edgeFrom = upper + Vector(0, 0.6, 0);
		vector edgeTo = Vector(lower[0], upper[1] + 0.6, lower[2]);
		if (NavBlocked(edgeFrom, edgeTo))
			return;
		// A solid face under the lip must be reachable from the lower cell.
		vector liftFrom = lower + Vector(0, 0.65, 0);
		vector liftTo = Vector(upper[0], lower[1] + 0.65, upper[2]);
		if (!NavBlocked(liftFrom, liftTo))
		{
			liftFrom[1] = upper[1] - 0.15;
			liftTo[1] = liftFrom[1];
			if (!NavBlocked(liftFrom, liftTo))
				return;
		}
		NavJoin(a, b, true);
	}

	// ---------------------------------------------------------------- file

	protected void NavSave()
	{
		if (!FileExist("$profile:Bots"))
			MakeDirectory("$profile:Bots");
		if (!FileExist(DIR))
			MakeDirectory(DIR);
		FileHandle f = OpenFile(FilePath(), FileMode.WRITE);
		if (!f)
			return;
		FPrintln(f, "BOTSNAV " + VERSION + " " + Center[0] + " " + Center[1] + " " + Center[2] + " " + R);
		for (int i = 0; i < m_Y.Count(); i++)
		{
			float rel = m_Y[i] - Center[1];
			int g = 0;
			if (m_Ground[i])
				g = 1;
			FPrintln(f, "n " + m_IX[i] + " " + m_IZ[i] + " " + rel + " " + g);
		}
		for (int a = 0; a < m_Adj.Count(); a++)
		{
			foreach (int t : m_Adj[a])
			{
				if (t >= 0 && t > a)
					FPrintln(f, "w " + a + " " + t);
				int c = -t - 1;
				if (t < 0 && c > a)
					FPrintln(f, "c " + a + " " + c);
			}
		}
		CloseFile(f);
	}

	protected static bool HeaderMatches(array<string> parts, vector center, int radius)
	{
		if (parts.Count() < 6 || parts[1].ToInt() != VERSION || parts[5].ToInt() != radius)
			return false;
		vector savedCenter = Vector(parts[2].ToFloat(), parts[3].ToFloat(), parts[4].ToFloat());
		return vector.Distance(savedCenter, center) <= 1.0;
	}

	static bool IsObsoleteCache(string path, BotsCamp camp)
	{
		FileHandle file = OpenFile(path, FileMode.READ);
		if (!file)
			return false;
		string header;
		int read = FGets(file, header);
		string firstRecord;
		int recordLength = FGets(file, firstRecord);
		CloseFile(file);
		if (read <= 0)
			return false;
		array<string> parts = new array<string>();
		header.Split(" ", parts);
		if (parts.Count() == 0 || parts[0] != "BOTSNAV")
			return false;
		if (!camp || recordLength <= 0)
			return true;
		int radius = Math.Round(Math.Clamp(camp.Radius + camp.Aggro, 20, 150));
		return !HeaderMatches(parts, camp.Pos, radius);
	}

	protected bool NavLoad()
	{
		string path = FilePath();
		if (!FileExist(path))
			return false;
		FileHandle f = OpenFile(path, FileMode.READ);
		if (!f)
			return false;
		string line;
		bool headOk = false;
		array<string> parts = new array<string>();
		while (FGets(f, line) > 0)
		{
			parts.Clear();
			line.Split(" ", parts);
			if (parts.Count() == 0)
				continue;
			string kind = parts[0];
			if (kind == "BOTSNAV")
			{
				if (!HeaderMatches(parts, Center, R))
					break;
				headOk = true;
				continue;
			}
			if (!headOk)
				break;
			if (kind == "n" && parts.Count() >= 5)
			{
				float y = parts[3].ToFloat() + Center[1];
				int idx = AddNode(parts[1].ToInt(), parts[2].ToInt(), y, parts[4].ToInt() == 1);
				if (m_Ground[idx])
					m_GroundAt.Set(NavKey(m_IX[idx], m_IZ[idx]), idx);
			}
			else if ((kind == "w" || kind == "c") && parts.Count() >= 3)
			{
				int a = parts[1].ToInt();
				int b = parts[2].ToInt();
				if (a >= 0 && b >= 0 && a < m_Y.Count() && b < m_Y.Count())
					NavJoin(a, b, kind == "c");
			}
		}
		CloseFile(f);
		if (m_Y.Count() == 0)
			headOk = false;
		if (!headOk)
		{
			m_IX.Clear();
			m_IZ.Clear();
			m_Y.Clear();
			m_Ground.Clear();
			m_Adj.Clear();
			m_Cols.Clear();
			m_GroundAt.Clear();
		}
		return headOk;
	}

	// ---------------------------------------------------------------- ways

	// the node a man standing at p is on (its cell or a neighbour, its floor within 1.3 m); -1 = none
	int NodeAt(vector p)
	{
		float fx = p[0] - Center[0];
		float fz = p[2] - Center[2];
		int cx = Math.Round(fx);
		int cz = Math.Round(fz);
		int best = -1;
		float bestScore = 1000000;
		for (int dx = -1; dx <= 1; dx++)
		{
			for (int dz = -1; dz <= 1; dz++)
			{
				int cellX = cx + dx;
				int cellZ = cz + dz;
				if (cellX * cellX + cellZ * cellZ > R * R)
					continue;
				array<int> col;
				if (!m_Cols.Find(NavKey(cellX, cellZ), col))
					continue;
				foreach (int i : col)
				{
					float dy = Math.AbsFloat(m_Y[i] - p[1]);
					if (dy > 1.3)
						continue;
					float score = BotsUtil.Dist2D(NodePos(i), p) + dy;
					if (score < bestScore)
					{
						bestScore = score;
						best = i;
					}
				}
			}
		}
		return best;
	}

	bool IsFloor(int i)
	{
		return i >= 0 && !m_Ground[i];
	}

	// a way between «from» and «to» when one of them stands on a floor of the map. The other one either on a
	// node too, or on the ground (then the way ends at the entry nearest to him: the navmesh does the rest).
	// The way is given from «from» on
	bool Route(vector from, vector to, array<vector> way, vector avoid = "0 0 0")
	{
		way.Clear();
		if (!Ready)
			return false;
		int s = NodeAt(from);
		int g = NodeAt(to);
		bool fromLow = from[1] - GetGame().SurfaceY(from[0], from[2]) < 0.6;
		bool toLow = to[1] - GetGame().SurfaceY(to[0], to[2]) < 0.6;
		int src;
		int dst;
		vector other;
		bool otherLow;
		bool reverse;
		if (IsFloor(g))
		{
			src = g;
			dst = s;
			other = from;
			otherLow = fromLow;
			reverse = false;
		}
		else if (IsFloor(s))
		{
			src = s;
			dst = g;
			other = to;
			otherLow = toLow;
			reverse = true;
		}
		else
		{
			return false;
		}
		int blockedNode = -1;
		if (avoid != vector.Zero)
		{
			blockedNode = NodeAt(avoid);
			if (blockedNode == src || blockedNode == dst)
				blockedNode = -1;
		}
		int n = m_Y.Count();
		array<int> dist = new array<int>();
		array<int> parent = new array<int>();
		dist.Resize(n);
		parent.Resize(n);
		for (int i = 0; i < n; i++)
		{
			dist[i] = -1;
			parent[i] = -1;
		}
		array<ref array<int>> buckets = new array<ref array<int>>();
		dist[src] = 0;
		PushBucket(buckets, 0, src);
		int bestNode = -1;
		float bestTotal = 1000000;
		for (int c = 0; c < buckets.Count(); c++)
		{
			if (c >= bestTotal)
				break;
			array<int> bucket = buckets[c];
			if (!bucket)
				continue;
			for (int b = 0; b < bucket.Count(); b++)
			{
				int cur = bucket[b];
				if (dist[cur] != c)
					continue;
				float total = -1;
				if (cur == dst)
					total = c;
				else if (otherLow && m_Ground[cur])
					total = c + BotsUtil.Dist2D(NodePos(cur), other);
				if (total >= 0 && total < bestTotal)
				{
					bestTotal = total;
					bestNode = cur;
				}
				foreach (int t : m_Adj[cur])
				{
					int nb = t;
					int cost = 1;
					if (t < 0)
					{
						nb = -t - 1;
						cost = 4;                    // a climb: a detour of a few steps is better
					}
					if (nb == blockedNode)
						continue;
					int nc = c + cost;
					if (dist[nb] >= 0 && dist[nb] <= nc)
						continue;
					dist[nb] = nc;
					parent[nb] = cur;
					PushBucket(buckets, nc, nb);
				}
			}
		}
		if (bestNode < 0)
			return false;
		array<vector> chain = new array<vector>();
		int at = bestNode;
		while (at >= 0)
		{
			chain.Insert(NodePos(at));
			at = parent[at];
		}
		// chain: from the end found back to src
		if (!reverse)
		{
			foreach (vector p : chain)
				way.Insert(p);
		}
		else
		{
			for (int k = chain.Count() - 1; k >= 0; k--)
				way.Insert(chain[k]);
		}
		return way.Count() > 0;
	}

	protected void PushBucket(array<ref array<int>> buckets, int cost, int node)
	{
		while (buckets.Count() <= cost)
			buckets.Insert(null);
		if (!buckets[cost])
			buckets[cost] = new array<int>();
		buckets[cost].Insert(node);
	}
};
