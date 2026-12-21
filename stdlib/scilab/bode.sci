function bode(sys, varargin)
  [f, r] = %sci_frange(sys, varargin); u = "Hz";
  for k = 1:size(varargin), if type(varargin(k)) == 10 then if varargin(k) == "rad" then f = f * 2 * %pi; u = "rad/s"; end, end, end
  %sci_grp();
  %gui_subplot(2, 1, 1); %gui_semilogx(f, 20 * log10(abs(r)), "b"); xgrid(-1); ylabel("Magnitude (dB)");
  %gui_subplot(2, 1, 2); %gui_semilogx(f, phasemag(r), "b"); xgrid(-1); xlabel("Frequency (" + u + ")"); ylabel("Phase (degree)");
endfunction
