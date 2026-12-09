x = [0 1 1 0 0.5]; y = [0 0 1 1 0.5];
t = delaunay(x,y);
disp(sortrows(sort(t,2)))
xr = [0 2 1 3 0.5 2.5 1.2 0.2]; yr = [0 0 1.1 0.9 2 2.2 0.4 1.0];
t = delaunay(xr, yr);
disp(size(t))
tt = sortrows(sort(t,2)); disp(tt)
% orientation: all counter-clockwise
a = 0; for k=1:rows(t), p=t(k,:); a = a + (xr(p(2))-xr(p(1)))*(yr(p(3))-yr(p(1))) - (xr(p(3))-xr(p(1)))*(yr(p(2))-yr(p(1))); end
disp(a > 0)
ok = true; for k=1:rows(t), p=t(k,:); ok = ok && ((xr(p(2))-xr(p(1)))*(yr(p(3))-yr(p(1))) - (xr(p(3))-xr(p(1)))*(yr(p(2))-yr(p(1))) > 0); end
disp(ok)
idx = tsearch(xr', yr', t, [0.9 1.5 -1 2.2], [0.3 0.9 0 1.0]);
tq = delaunay(xr, yr);
disp(isnan(idx)')
[in, on] = inpolygon([0 0.5 1 2 0.5], [0 0.5 0 2 1], [0 1 1 0], [0 0 1 1])
inp = inpolygon(0.5, 0.5, [0 1 1 0], [0 0 1 1])
inpolygon([1 2;3 4], [1 2;3 4], [0 5 5 0], [0 0 3 3])
h = convhull([0 1 1 0 0.5], [0 0 1 1 0.5]); disp(sort(h(1:end-1))'), disp(numel(h))
[h, a] = convhull([0 2 2 0 1], [0 0 2 2 1]); disp(a)
d = dsearchn([0 0;1 0;1 1], [0.9 0.1; 0.1 0.2])'
[xx, yy] = meshgrid(0:3, 0:3); zz = xx + 2*yy;
zi = griddata(xx(:)+1e-3*sin(7*(1:16)'), yy(:)+1e-3*cos(5*(1:16)'), zz(:), [0.5 1.5 2.5], [0.5 1.5 2.5], 'linear'); disp(round(zi*1000)/1000)
zi = griddata(xx(:), yy(:), zz(:), [0.2 2.6], [0.1 2.9], 'nearest')
zi = griddata(xx(:), yy(:), zz(:), [0.2 5], [0.1 2.9])
% random-ish larger set
n = 200; px = mod((1:n)*0.6180339887, 1)'; py = mod((1:n).^2*0.7548776662, 1)';
t = delaunay(px, py); disp(size(t))
% Euler: triangles = 2n - 2 - hull
hh = convhull(px, py); disp(rows(t) == 2*n - 2 - (numel(hh)-1))
ok = true; for k=1:rows(t), p=t(k,:); ok = ok && ((px(p(2))-px(p(1)))*(py(p(3))-py(p(1))) - (px(p(3))-px(p(1)))*(py(p(2))-py(p(1))) > 0); end, disp(ok)
