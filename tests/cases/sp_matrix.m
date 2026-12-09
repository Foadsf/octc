A = sparse([1 2 3],[1 2 3],[1 2 3])
B = sparse([1 2 3],[1 2 3],[1.5 2 -3])
D = sparse(3,3)
E = sparse([1 2],[1 2],[true true])
disp(A)
H = sparse([1],[1],[5])
s = sum(A)
x = A(2,2)
y = A(2,:)
z = A*[1;2;3]
w = A'
size(A)
nnz(A)
A == 2
speye(2)*0.5
-A
A(:)
class(A)
a=sparse([1 2],[1 2],[0.001 1000])
M = sparse([4 -1 0;-1 4 -1;0 -1 4]);
x = M \ [1;2;3]
full(M*M)
M + M
M(2,:) = [7 8 9]
M(5,5) = 1;
size(M)
[i,j,v] = find(M);
disp([i j v])
issparse(M), issparse(full(M))
A = sparse([1 1 2 3 3],[1 1 2 3 1],[1 2 3 4 5], 4, 4)
nzmax(A)
B = A';
C = A*B
D = A+B
E = A-B
F = A.*B
G = A*2 + 0
H = A/2
x = A(3,1)
r = A(2:3, [1 3])
v = A([1 5 9 12])
A(2,2) = 0;
A(4,4) = -7;
A
full(A)
S = spdiags([1 2 3;4 5 6;7 8 9], [-1 0 1], 3, 3)
full(S)
[B2,d] = spdiags(S)
T = speye(3,4)
nonzeros(A)'
spones(A)
K = [A; sparse(1,4)]
L = [A A]
M = A(:, 2)
N = sum(A, 2)
P = sum(A)
nnz(A)
abs(A)
any(A)
max(A)
u = tril(A)
w = triu(A, 1)
dd = diag(A)
DD = diag(sparse([1 2 3]))
issparse(A*[1 2 3 4]')
isequal(A, A)
A > 1
A .^ 2
2 * A
A(:, 1) = []
for c = sparse([1 2;3 4]), disp(c'), end
n = norm(sparse([1 2;3 4]), 1)
trace(sparse([1 2;3 4]))
reshape(sparse([1 0 2 0]), 2, 2)
spfun(@exp, sparse([1 0 2]))
logical(sparse([1 0 2]))
double(sparse([true false]))
~sparse([1 0])
nnz(sparse(1e5,1e5))
sparse([1 2 2],[1 1 1],[3 4 5])
sparse(2,3,7)
q = sparse(4,4); q(2,3) = 5; q(4,1) = 6
x = sparse([2 0;0 3]) \ [4;9]
y = [1 2] / sparse([2 0;0 4])
n = 200000;
e = ones(n,1);
T = spdiags([-e 2*e -e], -1:1, n, n);
b = ones(n,1);
x = T \ b;
printf('%d %d\n', nnz(T), issparse(T));
printf('%.6g %.6g\n', x(1), x(n/2));
printf('%d\n', norm(T*x - b, inf) < 1e-4);
% 2D Poisson
m = 60; I = speye(m); D1 = spdiags([-ones(m,1) 2*ones(m,1) -ones(m,1)], -1:1, m, m);
L = kron(I, D1) + kron(D1, I);
f = (1:m*m)'/ (m*m);
u = L \ f;
printf('%d\n', norm(L*u - f) < 1e-9);
printf('%.10g\n', sum(u));
A = sparse(1:50, 1:50, 4) + sparse(2:50, 1:49, -1, 50, 50) + sparse(1:48, 3:50, 0.5, 50, 50) + sparse(5,1,2,50,50);
rhs = (1:50)';
y = A \ rhs;
printf('%d\n', norm(A*y - rhs) < 1e-10);
printf('%.12g\n', y(7));
Y = A \ [rhs 2*rhs];
printf('%.12g\n', Y(7,2));
S = A \ sparse(rhs);
printf('%d %d\n', issparse(S), nnz(S));
z = (rhs' / A);
printf('%.12g\n', z(7));
printf('%d\n', isequal(A, A'));
printf('%d\n', nnz(A * A));
