% Paper properties and print output size (runs in GNU Octave and in octc)
f = figure('Visible', 'off', 'Position', [100 100 600 400]);
plot(1:10);
assert(strcmp(get(f, 'PaperPositionMode'), 'auto'));
assert(strcmp(get(f, 'PaperUnits'), 'inches'));
assert(isequal(get(f, 'PaperSize'), [8.5 11]));
assert(strcmp(get(f, 'PaperType'), 'usletter'));
assert(strcmp(get(f, 'PaperOrientation'), 'portrait'));
sppi = get(0, 'ScreenPixelsPerInch');
pp = get(f, 'PaperPosition');
assert(numel(pp) == 4);
assert(abs(pp(3) - 600 / sppi) < 1e-9 && abs(pp(4) - 400 / sppi) < 1e-9);
assert(abs(pp(1) - (8.5 - pp(3)) / 2) < 1e-9 && abs(pp(2) - (11 - pp(4)) / 2) < 1e-9);
set(f, 'PaperPosition', [1 1 4 3]);
assert(strcmp(get(f, 'PaperPositionMode'), 'manual'));
assert(isequal(get(f, 'PaperPosition'), [1 1 4 3]));
fn = [tempname() '.png'];
print(f, fn, '-dpng', '-r100');
info = imfinfo(fn);
assert(abs(info.Width - 400) <= 1 && abs(info.Height - 300) <= 1);
delete(fn);
set(f, 'PaperPositionMode', 'auto');
print(f, fn, '-dpng', '-r150');
info = imfinfo(fn);
assert(abs(info.Width - round(600 / sppi * 150)) <= 2);
delete(fn);
close(f);
% sizes are rounded down
f = figure('Visible', 'off', 'Position', [100 100 501 377]);
imagesc(magic(4));
print(f, fn, '-dpng', '-r150');
print(f, fn, '-dpng', '-r300');
info = imfinfo(fn);
assert(info.Width == floor(501 / sppi * 300) && info.Height == floor(377 / sppi * 300));
delete(fn);
% M x N x 3 data are colours: red, green, half blue over black
C = zeros(4, 6, 3); C(:, 1:2, 1) = 1; C(:, 3:4, 2) = 1; C(1:2, 5:6, 3) = 0.5;
for k = 1:3
  if k == 1, h = image(C); elseif k == 2, h = image(uint8(255 * C)); else, h = imagesc(single(C)); end
  assert(isequal(axis(), [0.5 6.5 0.5 4.5]));
  assert(isequal(size(get(h, 'CData')), [4 6 3]));
  print(f, fn, '-dpng', '-r150');
  A = double(imread(fn));
  px = @(x, y) reshape(A(round(y * rows(A)), round(x * columns(A)), :), 1, 3);
  assert(isequal(px(0.2, 0.4), [255 0 0]) && isequal(px(0.5, 0.4), [0 255 0]));
  assert(max(abs(px(0.8, 0.25) - [0 0 128])) <= 1 && isequal(px(0.8, 0.8), [0 0 0]));
  delete(fn);
end
close(f);
disp('PASS: gui_print');
