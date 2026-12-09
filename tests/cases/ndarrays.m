% N-D arrays: construction, shape, indexing, assignment, reductions, cat, display
A = zeros(2, 3, 4);
disp(size(A)); disp(ndims(A)); disp(numel(A));
printf('%d ', size(A, 3), size(A, 4), size(A, 2)); printf('\n');
[r, c] = size(A); printf('%d %d\n', r, c);
[r, c, p] = size(A); printf('%d %d %d\n', r, c, p);
[r, c, p, q] = size(A); printf('%d %d %d %d\n', r, c, p, q);
B = reshape(1:24, 2, 3, 4);
B
x = B(2, 3, 4)
y = B(:, :, 2)
z = B(1, :, 3)
w = B(:, 2, :)
v = squeeze(B(1, 2, :))
B(:, :, 5) = ones(2, 3);
disp(size(B));
C = B;
C(2, 1, 3) = -7;
disp(C(:, :, 3));
C(:, :, 1) = [];
disp(size(C));
D = cat(3, [1 2; 3 4], [5 6; 7 8], [9 10; 11 12]);
D
s1 = sum(D, 3)
s2 = sum(D)
s3 = sum(D(:))
m3 = mean(D, 3)
mx = max(D, [], 3)
[mn, im] = min(D, [], 3)
md = median(D, 3)
pr = prod(D, 3)
an = any(D > 10, 3)
al = all(D > 0, 3)
cs = cumsum(D, 3)
E = D * 2 + 1;
disp(size(E));
F = D(:, :, 1) + D(:, :, 3)
G = D .* D;
disp(G(:, :, 2));
H = isnan(D);
disp(size(H));
N = NaN(2, 2, 2);
N(1, 1, 2) = 5;
n = sum(~isnan(N), 3)
N(isnan(N)) = 0
O = ones(2, 2, 2, 'int8')
class(O)
P = permute(reshape(1:12, 2, 3, 2), [3 1 2]);
disp(size(P)); disp(P(:)');
Q = repmat([1 2], [2 1 3]);
disp(size(Q));
R = rand(3, 4, 2) < 2;
disp(all(R(:)));
L = linspace(0, 1, 3);
T = reshape([10 20], 1, 1, 2) + [1 2; 3 4]
U = reshape([1 2; 3 4], 1, 1, 4);
disp(size(U));
V = zeros(3, 3, 1);
disp(size(V)); disp(ndims(V));
W = D;
W(:, :, end + 1) = 0;
disp(size(W));
k = 0;
for page = 1:size(D, 3)
  k = k + D(1, 1, page);
end
disp(k)
isequal(D, cat(3, [1 2; 3 4], [5 6; 7 8], [9 10; 11 12]))
isequal(D, D(:, :, 1))
c = cell(2, 2, 2);
disp(size(c));
st(2, 1, 2).a = 1;
disp(size(st));
Z = D(:, :, [3 1]);
disp(Z(:)');
Z(:, :, 2) = 100
disp(numel(D(:, :, 2:3)))
max(D(:))
nnz(D > 6)
