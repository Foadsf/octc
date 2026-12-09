% images: PNG/BMP/JPEG round trips and decoding, imfinfo, indexed images, alpha (self-created data)
base = tempname();
mkdir(base);
g = uint8(mod((0:7)' * 31 + (0:11) * 17, 256));
f = fullfile(base, 'g.png');
imwrite(g, f);
h = imread(f);
printf('%s %s %d\n', class(h), mat2str(size(h)), isequal(h, g));
info = imfinfo(f);
printf('%s %d %d %d %s\n', info.Format, info.Width, info.Height, info.BitDepth, info.ColorType);
% 16-bit
g16 = uint16([0 1 255 256 65535; 1000 2000 3000 4000 5000]);
f = fullfile(base, 'g16.png');
imwrite(g16, f);
h = imread(f);
printf('%s %d\n', class(h), isequal(h, g16));
info = imfinfo(f);
printf('%d\n', info.BitDepth);
% logical
b = logical([1 0 1 1; 0 0 1 0]);
f = fullfile(base, 'b.png');
imwrite(b, f);
h = imread(f);
printf('%s %d\n', class(h), isequal(h, b));
% double in [0,1] is written as 16-bit
d = [0 0.5 1; 0.25 0.75 0.125];
f = fullfile(base, 'd.png');
imwrite(d, f);
h = imread(f);
printf('%s ', class(h)); printf('%d ', h); printf('\n');
% indexed PNG (8-bit palette, embedded bytes)
pb = uint8([137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,6,0,0,0,4,8,3,0,0,0,154,218,190,113,0,0,0,60,80,76,84,69,0,255,0,12,245,37,24,235,74,36,225,111,48,215,148,60,205,185,72,195,222,84,185,3,96,175,40,108,165,77,120,155,114,132,145,151,144,135,188,156,125,225,168,115,6,180,105,43,192,95,80,204,85,117,216,75,154,228,65,191,12,63,94,95,0,0,0,36,73,68,65,84,120,156,99,96,96,102,227,228,225,103,96,229,224,230,19,100,96,224,226,21,16,102,98,101,224,23,98,100,97,231,2,0,11,152,0,221,246,197,114,125,0,0,0,0,73,69,78,68,174,66,96,130]);
f = fullfile(base, 'i.png');
fid = fopen(f, 'wb'); fwrite(fid, pb, 'uint8'); fclose(fid);
[h, m] = imread(f);
printf('%s %s %d\n', class(h), mat2str(size(h)), sum(double(h(:))));
printf('%s %s %.4f\n', class(m), mat2str(size(m)), sum(m(:)));
info = imfinfo(f);
printf('%s %d\n', info.ColorType, info.BitDepth);
[r, gg, bb] = ind2rgb(h, m);
printf('%.4f %.4f %.4f\n', sum(r(:)), sum(gg(:)), sum(bb(:)));
x = uint8([0 1 2; 2 1 0]);
map = [1 0 0; 0 1 0; 0 0 1];
[r, gg, bb] = ind2rgb(x, map);
printf('%s ', mat2str(r), mat2str(gg), mat2str(bb)); printf('\n');
f = fullfile(base, 'i2.png');
imwrite(x, map, f);
info = imfinfo(f);
printf('%s\n', info.ColorType);
% alpha channel
a = uint8([0 255; 128 64]);
f = fullfile(base, 'a.png');
imwrite(g(1:2, 1:2), f, 'Alpha', a);
[h, m, al] = imread(f);
printf('%d %d\n', isequal(h, g(1:2, 1:2)), isequal(al, a));
% BMP and PNG interlace-free gray, 8-bit
f = fullfile(base, 'g.bmp');
imwrite(g, f);
h = imread(f);
printf('%s %d\n', class(h), isequal(h, g));
info = imfinfo(f);
printf('%s %d %d\n', info.Format, info.Width, info.Height);
% decoding of an embedded greyscale JPEG
jb = uint8([255,216,255,224,0,16,74,70,73,70,0,1,1,0,0,1,0,1,0,0,255,219,0,67,0,3,2,2,3,2,2,3,3,3,3,4,3,3,4,5,8,5,5,4,4,5,10,7,7,6,8,12,10,12,12,11,10,11,11,13,14,18,16,13,14,17,14,11,11,16,22,16,17,19,20,21,21,21,12,15,23,24,22,20,24,18,20,21,20,255,192,0,11,8,0,8,0,16,1,1,17,0,255,196,0,31,0,0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0,0,1,2,3,4,5,6,7,8,9,10,11,255,196,0,181,16,0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125,1,2,3,0,4,17,5,18,33,49,65,6,19,81,97,7,34,113,20,50,129,145,161,8,35,66,177,193,21,82,209,240,36,51,98,114,130,9,10,22,23,24,25,26,37,38,39,40,41,42,52,53,54,55,56,57,58,67,68,69,70,71,72,73,74,83,84,85,86,87,88,89,90,99,100,101,102,103,104,105,106,115,116,117,118,119,120,121,122,131,132,133,134,135,136,137,138,146,147,148,149,150,151,152,153,154,162,163,164,165,166,167,168,169,170,178,179,180,181,182,183,184,185,186,194,195,196,197,198,199,200,201,202,210,211,212,213,214,215,216,217,218,225,226,227,228,229,230,231,232,233,234,241,242,243,244,245,246,247,248,249,250,255,218,0,8,1,1,0,0,63,0,249,147,224,71,195,255,0,248,247,253,223,167,106,253,22,248,17,240,255,0,254,61,255,0,119,233,218,191,255,217]);
f = fullfile(base, 'j.jpg');
fid = fopen(f, 'wb'); fwrite(fid, jb, 'uint8'); fclose(fid);
j = imread(f);
printf('%s %s %d\n', class(j), mat2str(size(j)), sum(double(j(:))));
printf('%d ', j(1, :)); printf('\n');
info = imfinfo(f);
printf('%s %d %d\n', info.Format, info.Width, info.Height);
% writing a JPEG and reading it back keeps the size and is close to the input
f = fullfile(base, 'w.jpg');
imwrite(g, f, 'Quality', 100);
j = imread(f);
printf('%s %s %d\n', class(j), mat2str(size(j)), max(abs(double(j(:)) - double(g(:)))) < 12);
% error cases
try
  imread(fullfile(base, 'missing.png'));
catch err
  printf('error raised\n');
end
confirm_recursive_rmdir(false);
rmdir(base, 's');