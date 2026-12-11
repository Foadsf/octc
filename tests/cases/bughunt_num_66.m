% bwlabeln is a Forge image-package function in Octave; octc provides it
% as a builtin. Guard so the case also passes under core Octave.
if exist('bwlabeln') ~= 0
  [L, n] = bwlabeln(ones(2, 2, 2, 2, 2, 2, 2));
  assert(n == 1);
  assert(isequal(size(L), [2 2 2 2 2 2 2]));
end
disp('ok bughunt_num_66');
