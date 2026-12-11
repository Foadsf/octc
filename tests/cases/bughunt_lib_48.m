% C48: fractional powers of diagonal matrices
assert(max(max(abs([4 0; 0 9]^0.5 - [2 0; 0 3]))) < 1e-12);
assert(max(max(abs(eye(2)^0.5 - eye(2)))) < 1e-12);
M = [-4 0; 0 9]^0.5;
assert(abs(M(1, 1) - 2i) < 1e-12 && abs(M(2, 2) - 3) < 1e-12);
assert(max(max(abs([8 0; 0 27]^(1/3) - [2 0; 0 3]))) < 1e-12);
disp('ok bughunt_lib_48')
