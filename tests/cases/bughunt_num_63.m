x = [1 2; 3 4];
caught = 0;
try
  fftshift(x, 100);
catch
  caught = 1;
end
assert(caught == 1);
caught = 0;
try
  ifftshift(x, 3);
catch
  caught = 1;
end
assert(caught == 1);
assert(isequal(fftshift(x, 1), [3 4; 1 2]));
disp('ok bughunt_num_63');
