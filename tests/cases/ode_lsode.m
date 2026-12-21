% lsode: ODEPACK DLSODE semantics (stiff BDF default, user Jacobian, Adams, options, failures)
f = @(x, t) [x(2); -x(1)];
t = linspace (0, 2*pi, 5)';
[X, istate, msg] = lsode (f, [1; 0], t);
printf ('%.10f %.10f\n', X');
printf ('%d %s\n', istate, msg);
g = @(y, t) [-0.04*y(1) + 1e4*y(2)*y(3); 0.04*y(1) - 1e4*y(2)*y(3) - 3e7*y(2)^2; 3e7*y(2)^2];
J = @(y, t) [-0.04, 1e4*y(3), 1e4*y(2); 0.04, -1e4*y(3) - 6e7*y(2), -1e4*y(2); 0, 6e7*y(2), 0];
lsode_options ('relative tolerance', 1e-8);
lsode_options ('absolute tolerance', 1e-12);
tr = [0 0.4 40 4e4]';
Y1 = lsode (g, [1; 0; 0], tr);
Y2 = lsode ({g, J}, [1; 0; 0], tr);
printf ('%.4e %.4e %.4e\n', Y1');  % Octave's own digits beyond this depend on its BLAS kernel for the CPU
printf ('%d\n', max (abs (Y1(:) - Y2(:))) < 1e-6);
lsode_options ('integration method', 'non-stiff');
Y3 = lsode (f, [0; 1], [0 1 2]');
printf ('%.10f %.10f\n', Y3');
lsode_options ('integration method', 'stiff');
lsode_options ('relative tolerance', sqrt (eps));
lsode_options ('absolute tolerance', sqrt (eps));
lsode_options ('step limit', 5);
[X4, is4, m4] = lsode (f, [1; 0], [0 10]');
disp (size (X4)); disp (is4); disp (m4);
try
  lsode (f, [1; 0], [0 10]');
catch err
  disp (err.message);
end
lsode_options ('step limit', 100000);
y = lsode (@(y, t) -y, 1, [0 1]');
printf ('%.10f\n', y(end));
