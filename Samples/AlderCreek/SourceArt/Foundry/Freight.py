"""Changes in masonry, machinery and window depth along the two main sightlines."""
from Fabrication import Draw, sin, cos, pi, samples, random


def mill(col,f):
    p=Draw('Sierra feed mill timber return','mill.side',2.15)
    rng=random.Random(1524)
    wall=40.51
    # West-facing planks and deep window recesses above the receiving doors.
    def box(x,y,z,a,b,c,m):
        p.box((wall-x,y,z),(a,b,c),m)
    fir=f.scanned("Mill siding","timber",(.371,.436,.407))
    paint=f.scanned("Mill paint","timber",(.933,.697,.417))
    window=f.pigment("Rolled industrial glass",(.043,.074,.081),.283,.205)
    for j in range(67):
        y=-2.74+j*.174
        color=rng.choice([fir,fir,fir,f.wood])
        box(.049,y,3.35,.084,.173,7.058,color)
        box(.094,y+.083,3.35,.034,.029,7.057,fir)
    for y in (-2.817, .205,3.71,7.6,8.974):
        box(.143,y,3.37,.198,.171,7.19,f.dark)
        for h in (.53,3.016,4.675,6.136):
            p.bolt((wall-.258,y,h),f.zinc,.021,(-1,0,0))
    for h in (.237,3.252,6.823):box(.155,3.08,h,.197,12.071,.18,f.iron)
    box(.163,2.98,5.186,.182,10.292,2.232,f.wine)
    for i in range(12):
        box(.266,2.99,4.196+.18*i,.042,10.135,.174,f.wine if i%4 else f.red)
    for z in (4.121,6.234):box(.291,2.99,z,.064,10.312,.062,f.porcelain)
    p.label("SIERRA  GRAIN",(wall-.306,2.99,5.497),8.443,f.letters,(-1,0),stretch=1.089)
    p.label("F E E D     *     S E E D     *     F L O U R",(wall-.305,2.99,4.501),6.762,f.porcelain,(-1,0))
    for y in (-1.29,1.46,4.35,7.386):
        box(.203,y,1.62,.104,2.185,3.106,f.iron)
        box(.274,y,1.597,.075,1.88,2.977,fir)
        for j in range(11):box(.319,y-.832+.167*j,1.347,.024,.017,2.344,f.dark)
        for i in range(4):
            box(.321,y+.405*(i-1.5),2.56,.058,.373,.539,window)
        for h in (.665,1.948):box(.346,y,h,.075,1.779,.098,f.oxidized)
        p.bar((wall-.393,y-.872,.684),(wall-.393,y+.872,1.932),.094,.059,f.wood,(1,0,0))
        p.bar((wall-.392,y+.933,3.244),(wall-1.46,y+.933,3.816),.098,.083,f.iron)
    # The short canopy clears the existing loading floor and the open lane.
    for x in samples(.204,1.699,14):
        box(x,2.99,3.907-.126*x,.119,11.835,.053,f.zinc)
    p.tube([(wall-1.733,-2.983,.016),(wall-1.733,-2.973,3.492),
            (wall-1.73,-2.799,3.669),(wall-1.731,8.926,3.669)],.076,f.iron,9)
    # Trussed service bridge to the silo head. Vertical caged ladder and safety rails.
    for z in (7.715,8.684):
        p.box((40,4.192,z),(5.216,.935,.087 if z<8 else .053),f.dark)
    for b in (-1,1):
        y=4.192+.422*b
        for i,x in enumerate(samples(37.544,42.535,7)):
            p.bar((x,y,7.731),(x,y,8.676),.042,.041,f.iron)
            if i<7:p.bar((x,y,7.715),(x+.701,y,8.676),.04,.048,f.oxidized)
    for y in (-2.672,-2.31):
        p.tube([(39.933,y,.164),(39.933,y,7.553),(40.036,y,7.714),(40.591,y,7.714)],.03,f.iron,9)
    for z in samples(.32,7.416,24):
        p.tube([(39.923,-2.703,z),(39.923,-2.257,z)],.019,f.iron,9)
    p.finish_asset(col)


def elevation(col,f):
    p=Draw("Painted west fire wall and standpipe","hotel.side",1.94)
    # Service stair on the elevated floors. Keep the back passage clear up to 3.5 m.
    x=21.342
    for z in (4.154,6.621):
        p.box((x-.546,3.862,z),(1.31,2.675,.109),f.dark)
        for j in range(16):
            p.box((x-.546,2.674+.157*j,z+.068),(1.298,.113,.04),f.iron)
        p.box((x-1.191,3.853,z+1.006),(.047,2.686,.047),f.zinc)
        for y in samples(2.538,5.161,19):
            p.box((x-1.191,y,z+.511),(.023,.023,.964),f.iron)
        for y in (2.728,5.002):
            p.bar((x,y,z-.765),(x-1.173,y,z-.069),.078,.052,f.iron,(1,0,0))
    for j in range(13):
        p.box((x-.618,5.19+j*.219,4.155+j*.205),(.954,.23,.057),f.iron)
    for u in (x-1.102,x-.174):
        p.bar((u,5.106,4.08),(u,7.931,6.628),.1,.05,f.dark,(1,0,0))
        p.bar((u,5.106,5.109),(u,7.931,7.655),.046,.042,f.iron,(1,0,0))
        for i in range(12):
            p.box((u,5.213+i*.229,4.691+i*.207),(.03,.03,1.04),f.iron)
    p.box((x-.527,7.991,6.615),(1.254,.542,.085),f.iron)
    p.box((x-.137,1.031,7.262),(.228,1.688,3.758),f.iron)
    p.box((x-.271,1.031,7.262),(.054,1.59,3.62),f.wine)
    for j,c in enumerate('HOTEL'):
        p.label(c,(x-.312,1.031,8.511-.588*j),.36 if c!='L' else .294,f.letters,(-1,0),stretch=1.019)
    p.tube([(x-.117,.113,.138),(x-.119,.113,5.608),(x-.102,.239,5.752),
            (x-.102,2.015,5.756),(x-.114,2.253,6.124),(x-.107,2.249,9.547)],.066,f.iron,12)
    for h in samples(.481,5.143,5):
        p.roll((x-.117,.113,h),(0,0,1),[(0,.079),(.012,.083),(.071,.083),(.079,.074)],f.oxidized,16,True)
    p.finish_asset(col)


def build(export, finishes):
    mill(export, finishes)
    elevation(export, finishes)

