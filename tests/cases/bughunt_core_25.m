% C25 (guard): whole-row/column deletion and growth keep shape and
% values. Deleting with both subscripts colon deletes the rows and
% keeps the column count.
A = zeros(0, 3);
A(:, :) = [];
assert(isequal(size(A), [0 3]))
A = ones(2, 3);
A(1:2, :) = [];
assert(isequal(size(A), [0 3]))
A = ones(2, 3);
A(:, 1:3) = [];
assert(isequal(size(A), [2 0]))
B = [1 + 1i 2; 3 4];
B(3, 3) = 5;
assert(isequal(size(B), [3 3]))
assert(B(3, 3) == 5)
D = zeros(3, 3);
D(1, :) = [];
assert(isequal(size(D), [2 3]))
E = [1 + 1i 2; 3 4];
E(:, 1) = [];
assert(isequal(size(E), [2 1]))
assert(E(1) == 2)
assert(E(2) == 4)
disp('ok bughunt_core_25')
