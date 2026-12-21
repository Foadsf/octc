mode(0)
A = [4 -2 1; -2 4 -2; 1 -2 4];
b = [11; -16; 17];
x = A \ b
A * x - b < 1e-12
det(A)
B = inv(A);
round(B * A)
A'
rank(A)
trace(A)
[L, U, P] = lu(A);
clean(P' * L * U - A)
R = chol(A);
norm(R' * R - A) < 1e-12
[Q, R] = qr(A);
norm(Q * R - A) < 1e-12
round(gsort(spec(A)) * 1e6) / 1e6
norm([3 4]), norm(A, 1), norm(A, "inf"), norm(A, "fro")
eye(3, 3), ones(2, 3), zeros(2, 2)
linspace(0, 1, 5)
A(2, :) = []
A(:, $+1) = [7; 8]
A(:)'
A($, $)
M = matrix(1:6, 2, 3)
M(:, 2)
M([%t %f], :)
M(M > 2)'
M(M > 4) = 0
[M; 9 9 9]
[M, [1; 2]]
diag([1 2 3])
triu(magic(3)), tril(magic(3))
kron([1 2], [1; 1])
sum(M), sum(M, "r"), sum(M, "c")
cumsum(1:5), cumprod(1:5), prod(1:5)
max(M), min(M, "r")
[m, k] = max([3 9 2])
mean([1 2 3 4]), median([3 1 2]), stdev([2 4 4 4 5 5 7 9])
gsort([3 1 2])
[s, k] = gsort([3 1 2], "g", "i")
gsort([3 1; 1 2; 2 0], "lr", "i")
unique([3 1 2 3 1])
union([1 2], [2 3]), intersect([1 2 3], [2 3 4]), setdiff([1 2 3], 2)
find([0 1 0 1])
repmat([1 2], 2, 2)
size(zeros(3, 4)), size(zeros(3, 4), "r"), size(zeros(3, 4), "*")
[r, c] = size(ones(2, 5))
H = ones(2, 2, 2);
size(H)
H(:, :, 2) = [1 2; 3 4];
H
1:0
[1 2; 3 4]^2
[1 2; 3 4] .^ 2
2 .^ [1 2 3]
[1 2; 3 4] ./ [2 2; 2 2]
expm(zeros(2, 2))
S = sparse([1 0 0; 0 0 2]);
full(S * 2)
nnz(S)
rand("seed", 0);
rand(2, 2)
grand("setsd", 1);
grand(1, 5, "uin", 1, 6)
