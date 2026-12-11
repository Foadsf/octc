caught = 0;
try
  [t, y] = ode45(@(t, y) -y, [0 0], 1);
catch
  caught = 1;
end
assert(caught == 1);
[t, y] = ode45(@(t, y) -y, [0 1], 1);
assert(abs(y(end) - exp(-1)) < 1e-4);
disp('ok bughunt_num_80');
