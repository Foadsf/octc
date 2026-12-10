% C46: lu with one output returns U
A = [2 1; 1 3];
[L, U] = lu(A);
assert(isequal(lu(A), U));
assert(isequal(size(lu(A)), [2 2]));
assert(lu(A)(1, 1) == 2 && lu(A)(2, 1) == 0);
disp('ok bughunt_lib_46')
