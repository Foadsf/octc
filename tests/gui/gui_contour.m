% contour family and xline/yline; runs unchanged in GNU Octave 11 (qt) and octc
f = figure('Visible', 'off', 'Position', [100 100 600 450]);
[x, y] = meshgrid(linspace(-2, 2, 21));
z = x.^2 + y.^2;

% --- contourc returns the exact contour matrix: [level n; x1 x2 ...; y1 y2 ...] segments
C = contourc(x(1, :), y(:, 1), z, [1 2]);
k = 1; lv = [];
while k <= size(C, 2)
  lv(end + 1) = C(1, k);
  k += C(2, k) + 1;
end
assert(isequal(unique(lv), [1 2]));

% --- [C,h] = contour(...)
ax = axes('Parent', f);
[C2, h] = contour(ax, x, y, z, [1 2]);
assert(isequal(C2, C));
assert(strcmp(get(h, 'Type'), 'hggroup') || strcmp(get(h, 'Type'), 'contour'));
assert(isequal(get(h, 'LevelList'), [1 2]));
assert(strcmp(get(h, 'Fill'), 'off'));
assert(isequal(get(h, 'ZData'), z));
assert(~isempty(get(h, 'Children')));

% --- level count and level list
cla(ax);
[~, h] = contour(ax, x, y, z, 5);
assert(numel(get(h, 'LevelList')) == 6);
cla(ax);
[~, h] = contour(ax, x, y, z);
assert(strcmp(get(h, 'LevelListMode'), 'auto'));
set(h, 'LevelList', [0.5 1.5]);
assert(isequal(get(h, 'LevelList'), [0.5 1.5]));
set(h, 'LineColor', 'r', 'LineWidth', 2);
assert(isequal(get(h, 'LineColor'), [1 0 0]) || strcmp(get(h, 'LineColor'), 'r'));
assert(get(h, 'LineWidth') == 2);

% --- contourf
cla(ax);
[Cf, hf] = contourf(ax, x, y, z, 4);
assert(strcmp(get(hf, 'Fill'), 'on'));
assert(numel(get(hf, 'LevelList')) == 5);
assert(~isempty(Cf));
assert(~isempty(findobj(hf, 'Type', 'patch')));

% --- clabel adds text labels
cla(ax);
[Cc, hc] = contour(ax, x, y, z, [0.5 1 2 3]);
t = clabel(Cc, hc);
assert(numel(t) >= 1 && all(ishghandle(t)));
assert(ischar(get(t(1), 'String')) && ~isempty(get(t(1), 'String')));

% --- contour3 lies at the level heights
cla(ax);
[C3, h3] = contour3(ax, x, y, z, [1 2]);
kids = get(h3, 'Children');
zs = [];
for kk = 1:numel(kids)
  if strcmp(get(kids(kk), 'Type'), 'patch')
    zd = get(kids(kk), 'ZData');
    zs(end + 1) = mean(zd(:));
  end
end
assert(all(ismember(round(zs * 1e6) / 1e6, [1 2])));
v = get(ax, 'View');
assert(v(2) ~= 90);

% --- xline / yline
cla(ax);
plot(ax, 1:5, 1:5);
hx = xline(ax, 3);
assert(isequal(get(hx, 'Value'), 3));
hy = yline(ax, 2.5, '--r', 'half');
assert(isequal(get(hy, 'Value'), 2.5));
assert(strcmp(get(hy, 'LineStyle'), '--'));
assert(strcmp(get(hy, 'Label'), 'half'));
set(hx, 'Value', 4);
assert(get(hx, 'Value') == 4);
close(f);
disp('PASS: gui_contour');
