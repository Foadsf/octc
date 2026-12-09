% 3-D axes, surfaces, view, limits, colour mapping, lights; runs unchanged in GNU Octave 11 (qt) and octc
f = figure('Visible', 'off', 'Position', [100 100 600 450]);
[x, y] = meshgrid(linspace(-2, 2, 21));
z = x .* exp(-x.^2 - y.^2);

% --- surf creates a surface object with the data it was given
ax = axes('Parent', f);
h = surf(ax, x, y, z);
assert(strcmp(get(h, 'Type'), 'surface'));
assert(isequal(get(h, 'XData'), x) && isequal(get(h, 'YData'), y) && isequal(get(h, 'ZData'), z));
assert(isequal(get(h, 'CData'), z));
assert(strcmp(get(h, 'FaceColor'), 'flat'));
assert(isequal(get(h, 'EdgeColor'), [0 0 0]));
assert(get(h, 'FaceAlpha') == 1);
assert(isequal(get(ax, 'View'), [-37.5 30]));
assert(get(ax, 'ZLim')(1) <= min(z(:)) && get(ax, 'ZLim')(2) >= max(z(:)));
assert(strcmp(get(ax, 'ZLimMode'), 'auto'));

% --- property changes
set(h, 'FaceColor', 'interp', 'EdgeColor', 'none', 'FaceAlpha', 0.5);
assert(strcmp(get(h, 'FaceColor'), 'interp') && strcmp(get(h, 'EdgeColor'), 'none') && get(h, 'FaceAlpha') == 0.5);
set(h, 'FaceColor', [0.2 0.4 0.6]);
assert(isequal(get(h, 'FaceColor'), [0.2 0.4 0.6]));
set(h, 'CData', 2 * z);
assert(isequal(get(h, 'CData'), 2 * z));

% --- view forms
view(ax, 2);
assert(isequal(get(ax, 'View'), [0 90]));
view(ax, 3);
assert(isequal(get(ax, 'View'), [-37.5 30]));
view(ax, [30 45]);
assert(isequal(get(ax, 'View'), [30 45]));
view(ax, 10, 20);
assert(isequal(get(ax, 'View'), [10 20]));
[az, el] = view(ax);
assert(az == 10 && el == 20);

% --- z axis
zlim(ax, [-1 1]);
assert(isequal(get(ax, 'ZLim'), [-1 1]) && strcmp(get(ax, 'ZLimMode'), 'manual'));
assert(isequal(zlim(ax), [-1 1]));
zlabel(ax, 'height');
assert(strcmp(get(get(ax, 'ZLabel'), 'String'), 'height'));
set(ax, 'ZTick', [-1 0 1]);
assert(isequal(get(ax, 'ZTick'), [-1 0 1]));
set(ax, 'ZTickLabel', {'lo', 'mid', 'hi'});
assert(isequal(get(ax, 'ZTickLabel'), {'lo'; 'mid'; 'hi'}) || isequal(get(ax, 'ZTickLabel'), {'lo', 'mid', 'hi'}) || ischar(get(ax, 'ZTickLabel')));
set(ax, 'ZGrid', 'on');
assert(strcmp(get(ax, 'ZGrid'), 'on'));
set(ax, 'ZDir', 'reverse');
assert(strcmp(get(ax, 'ZDir'), 'reverse'));
set(ax, 'ZDir', 'normal');

% --- colour limits and colormap
caxis(ax, [-0.5 0.5]);
assert(isequal(get(ax, 'CLim'), [-0.5 0.5]) && strcmp(get(ax, 'CLimMode'), 'manual'));
assert(isequal(caxis(ax), [-0.5 0.5]));
colormap(f, jet(32));
assert(isequal(size(get(f, 'Colormap')), [32 3]));
set(h, 'CDataMapping', 'direct');
assert(strcmp(get(h, 'CDataMapping'), 'direct'));

% --- mesh, surfc, meshc, pcolor
cla(ax);
h2 = mesh(ax, x, y, z);
assert(strcmp(get(h2, 'Type'), 'surface') && strcmp(get(h2, 'FaceColor'), 'none') || isequal(get(h2, 'FaceColor'), [1 1 1]));
cla(ax);
hc = surfc(ax, x, y, z);
assert(numel(hc) >= 1);
assert(~isempty(findobj(ax, 'Type', 'surface')));
cla(ax);
hp = pcolor(ax, x, y, z);
assert(strcmp(get(hp, 'Type'), 'surface'));
assert(isequal(get(ax, 'View'), [0 90]));

% --- aspect, equal, tight
cla(ax);
surf(ax, x, y, z);
daspect(ax, [1 1 1]);
assert(isequal(get(ax, 'DataAspectRatio'), [1 1 1]) && strcmp(get(ax, 'DataAspectRatioMode'), 'manual'));
pbaspect(ax, [2 1 1]);
assert(isequal(get(ax, 'PlotBoxAspectRatio'), [2 1 1]));
cla(ax);
surf(ax, x, y, z);
axis(ax, 'tight');
assert(isequal(get(ax, 'XLim'), [-2 2]) && isequal(get(ax, 'YLim'), [-2 2]));
assert(abs(get(ax, 'ZLim')(1) - min(z(:))) < 1e-12 && abs(get(ax, 'ZLim')(2) - max(z(:))) < 1e-12);

% --- lights and shading
cla(ax);
hs = surf(ax, x, y, z);
shading(ax, 'interp');
assert(strcmp(get(hs, 'FaceColor'), 'interp') && strcmp(get(hs, 'EdgeColor'), 'none'));
shading(ax, 'flat');
assert(strcmp(get(hs, 'FaceColor'), 'flat') && strcmp(get(hs, 'EdgeColor'), 'none'));
shading(ax, 'faceted');
assert(strcmp(get(hs, 'FaceColor'), 'flat') && isequal(get(hs, 'EdgeColor'), [0 0 0]));
hl = light(ax, 'Position', [1 0 1], 'Style', 'infinite', 'Color', [1 1 0.8]);
assert(strcmp(get(hl, 'Type'), 'light') && isequal(get(hl, 'Position'), [1 0 1]));
assert(strcmp(get(hl, 'Style'), 'infinite') && isequal(get(hl, 'Color'), [1 1 0.8]));
lighting(ax, 'gouraud');
assert(strcmp(get(hs, 'FaceLighting'), 'gouraud'));
material(hs, 'shiny');
assert(get(hs, 'SpecularStrength') > 0.5);
set(hs, 'AmbientStrength', 0.3, 'DiffuseStrength', 0.7);
assert(get(hs, 'AmbientStrength') == 0.3 && get(hs, 'DiffuseStrength') == 0.7);

% --- colorbar
cla(ax);
surf(ax, x, y, z);
cb = colorbar(ax);
assert(strcmp(get(cb, 'Type'), 'axes'));
assert(strcmp(get(cb, 'Location'), 'eastoutside'));
colorbar(ax, 'off');

% --- rotate3d is accepted
rotate3d(f, 'on');
rotate3d(f, 'off');

% --- plot3
cla(ax);
t = linspace(0, 6 * pi, 50);
hp3 = plot3(ax, cos(t), sin(t), t);
assert(isequal(get(hp3, 'ZData'), t));
assert(get(ax, 'ZLim')(2) >= t(end));
close(f);
disp('PASS: gui_3d');
