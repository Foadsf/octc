% N-D arrays: dimension-aware library functions, edge cases and errors
A = reshape(1:24, 2, 3, 4);
s = sort(A, 3, 'descend');
disp(squeeze(s(1, 1, :))');
f = flip(A, 3);
disp(squeeze(f(2, 3, :))');
c = circshift(A, 1, 3);
disp(squeeze(c(1, 1, :))');
d = diff(A, 1, 3);
disp(size(d)); disp(unique(d(:))');
disp(isequal(A, reshape(1:24, 2, 12)));
disp(isequal(A, A));
disp(isequal(size(A), [2 3 4]));
[i, j] = find(A == 14);
printf('%d %d\n', i, j);
k = find(A > 22)'
m = mean(reshape(1:6, 1, 1, 6))
q = max(reshape([3 9 1 4], 1, 1, 4))
M = zeros(2, 2, 2);
M(M == 0) = 1:8;
M
M(:) = 0;
disp(sum(M(:)));
M(:, :, :) = 5;
disp(unique(M)');
M(end, end, end) = -1;
disp(M(8));
B = A;
B(:, :, 2:3) = [];
disp(size(B));
B(:, 2, :) = [];
disp(size(B));
X = A(:, :, end);
disp(X);
Y = A(end, :, :);
disp(size(Y));
Z = complex(ones(1, 2, 2), 2)
L = true(2, 1, 2)
I = int16(A(:, :, 1:2)) * 2
F = A(:, :, 1) > 3
H = reshape(1:16, 2, 2, 2, 2);
disp(size(H)); disp(ndims(H));
H(:, :, 2, 2)
s4 = sum(H, 4)
v = [];
v(2, 2, 2) = 7;
disp(size(v)); disp(nnz(v));
w = zeros(2, 3);
w(:, :, 2) = 1;
disp(size(w));
x = ones(3, 1, 2);
disp(size(x .* [1 2]));
try
  A(1, 2, 5)
catch err
  disp(err.message);
end
try
  ones(2, 2, 2) + ones(2, 3, 2);
catch err
  disp(err.message);
end
try
  A(:, :, 1) = ones(3, 3);
catch err
  disp(err.message);
end
t = num2cell(reshape(1:4, 1, 2, 2));
disp(size(t));
n = numel(A(:, 1, :))
e = zeros(2, 0, 3);
disp(size(e)); disp(isempty(e));
e
p = permute(A, [2 1 3]);
disp(size(p)); disp(p(:, :, 2));
r = ipermute(p, [2 1 3]);
disp(isequal(r, A));
cnt = 0;
for col = A
  cnt = cnt + 1;
end
disp(cnt)
disp(size(cat(4, ones(2, 2), zeros(2, 2))));
disp(size(cat(1, ones(2, 2, 3), zeros(1, 2, 3))));
disp(size([ones(2, 2, 2); zeros(1, 2, 2)]));
disp(size([ones(2, 2, 2), zeros(2, 1, 2)]));
nd = ndims(ones(1, 1, 1, 1))
sz = size(zeros(3, 1, 2), 2)
[a1, a2] = size(zeros(3, 4, 5))

% shape through arrayfun/cellfun, N-D struct and cell display
A = reshape(1:8, 2, 2, 2);
c = arrayfun(@(x) x * 2, A);
disp(size(c));
d = cellfun(@(x) x + 1, num2cell(A));
disp(size(d));
e = cellfun(@(x) {x}, num2cell(A));
disp(size(e));
f = logical(A > 3);
disp(size(f));
g = double(int8(A));
disp(size(g));
h = abs(-A);
disp(size(h));
st(1, 1, 2).x = 5;
st
c3 = cell(1, 1, 2)
m = A;
m(m > 4) = 0;
disp(m(:)');
n = any(A(:) > 7)
z = round(A / 3);
disp(size(z));
y = mod(A, 3);
disp(size(y));
p = A.^2;
disp(size(p));
q = 1 - A;
disp(size(q));
idx = find(A > 6);
disp(idx');
w = isnan(A) | A > 4;
disp(size(w));
v = A(:, :, 2)';
disp(v);
