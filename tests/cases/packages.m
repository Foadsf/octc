% package namespaces: +pkgdemo/scale.m, +pkgdemo/+geom/area.m, nested packages
disp(pkgdemo.scale(21))
disp(pkgdemo.scale(4, 5))
disp(pkgdemo.geom.area(3, 4))
[lo, hi] = pkgdemo.geom.deep.bounds([4 9 2 7]);
printf('%d %d\n', lo, hi);
disp(pkgdemo.geom.deep.unit())
f = @pkgdemo.scale;
disp(f(10, 3))
g = @pkgdemo.geom.area;
disp(g(2, 5))
disp(func2str(f))
disp(class(f))
vals = cellfun(@pkgdemo.scale, {1, 2, 3});
disp(vals)
disp(feval('pkgdemo.geom.area', 6, 7))
h = @(x) pkgdemo.scale(x) + pkgdemo.geom.area(x, x);
disp(h(3))
s.pkgdemo = 5;            % a variable named like a package shadows it
disp(s.pkgdemo)
r = pkgdemo.scale(2)(1);
disp(r)
