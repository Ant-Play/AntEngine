"""Fabrication helpers. Section curves in plan are CCW viewed from above."""
from math import cos, sin, pi, tau, dist
from CoachSurface import Shell, samples


def perimeter(x, y, half_x, half_y, front, rear=None, steps=9):
    rear = front if rear is None else rear
    for i,(sx,sy) in enumerate(((1,1),(-1,1),(-1,-1),(1,-1))):
        r = rear if sx>0 else front
        if not (0 < r <= min(half_x,half_y)):
            raise ValueError((r,half_x,half_y))
        for a in samples(i*pi/2,(i+1)*pi/2,steps):
            yield x+sx*(half_x-r)+r*cos(a), y+sy*(half_y-r)+r*sin(a)


class Panel(Shell):
    def skin(self, rows, mat, repeat=None, caps=True, *, flip=False, project=False, shift=(0,0)):
        """Connect closed design sections. Keep welds continuous and UV seam independent."""
        step = -1 if flip else 1
        count = len(rows[0])
        start = len(self.vertices)
        period = repeat or self.period
        distances = [0.]
        for i,a in enumerate(rows[0]):
            distances.append(distances[-1]+dist(a,rows[0][(i+1)%count])/period)
        v = 0.
        for j,row in enumerate(rows):
            assert len(row)==count
            self.vertices.extend(row)
            if not j:
                continue
            t = v + sum(dist(a,b) for a,b in zip(rows[j-1],row))/(count*period)
            base = start + (j-1)*count
            for i in range(count):
                a, b = base+i, base+(i+1)%count
                ids = (a,b,b+count,a+count)
                if project:
                    uv = [(self.vertices[k][0]/period+shift[0], self.vertices[k][1]/period+shift[1]) for k in ids]
                else:
                    l,r = distances[i]+shift[0],distances[i+1]+shift[0]
                    uv = ((l,v+shift[1]),(r,v+shift[1]),(r,t+shift[1]),(l,t+shift[1]))
                self.face(ids[::step],mat,True,uv[::step])
            v = t
        if caps:
            last = start + (len(rows)-1)*count
            for idx,sign in ((start,-step),(last,step)):
                ids = list(range(idx,idx+count))[::sign]
                self.face(ids,mat,False,[(self.vertices[k][0]/period+shift[0],
                                          self.vertices[k][1]/period+shift[1]) for k in ids])

    def press(self, sections, mat, steps=9, project=False, repeat=None):
        # Each row is (Z, X centre, Y centre, half depth, half width, nose, [heel]).
        rows = [[(x,y,z) for x,y in perimeter(*p,steps=steps)] for z,*p in sections]
        self.skin(rows,mat,caps=True,project=project,repeat=repeat)

    def sweep(self, path, radius, material, sides=10):
        self.tube(list(path),radius,material,sides)

    def pose(self, start, x, y, z, angle):
        c,s = cos(angle),sin(angle)
        self.vertices[start:] = [(x+c*a-s*b,y+c*b+s*a,z+h) for a,b,h in self.vertices[start:]]

    def fastener(self, x,y,z,r,metal,slot,sign=-1):
        self.roll((x,y,z),(sign,0,0),[(0,r),(.0011,r),(.0019,r*.78),(.0021,r*.37)],metal,16,True)
        self.box((x+sign*.00206,y,z),(.00037,1.29*r,.00088),slot)
