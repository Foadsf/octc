t = trace(speye(3));
assert(issparse(t) == 1);
assert(full(t) == 3);
disp('ok bughunt_num_81');
