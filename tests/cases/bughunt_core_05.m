% C5: zeros() rejects non-integer / non-finite / too-large dims; negative
% dims are treated as zero (Octave behaviour); "like" uses the prototype.
ok = false;
try
  z = zeros(2.9);
catch
  ok = true;
end
assert(ok)
assert(isequal(size(zeros(-3)), [0 0]))
assert(strcmp(class(zeros(2, 2, "like", int8(1))), "int8"))
assert(strcmp(class(zeros(2, 2, "like", "double")), "char"))
disp('ok bughunt_core_05')
