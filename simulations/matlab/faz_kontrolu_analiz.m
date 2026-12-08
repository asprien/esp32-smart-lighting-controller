%% ESP32 - Uc bolgeli aydinlatma | Asama 2: ideal faz kontrolu
% MATLAB base ile calisir; Simulink/Simscape lisansi gerektirmez.
% SABIT DIRENC (24 V RMS / 10 W = 57.6 ohm), ideal faz acisi varsayimi.
% Gercek triak/optotriyak fiziksel dogrulamasi DEĞILDIR.
clear; close all; clc;

kaynakRms = 24;          % V
f = 50;                 % Hz
R = 57.6;               % Ohm (10 W nominal)
fs = 100000;            % Hz (10 us ornekleme)
t = (0:(10 * fs / f - 1)) / fs;  % Tam 10 periyot
vin = sqrt(2) * kaynakRms * sin(2 * pi * f * t);
acilar = [0 30 60 90 120 150 180];
ucKanalAci = [30 90 150];

klasor = fileparts(mfilename('fullpath'));
sonuc = fullfile(fileparts(klasor), 'ornek_sonuclar_matlab');
if ~exist(sonuc, 'dir')
    mkdir(sonuc);
end

sonucTablo = zeros(numel(acilar), 7);
for k = 1:numel(acilar)
    a = acilar(k);
    faz = mod(2*pi*f*t, pi);  % Her yarim periyotta 0...pi
    iletim = faz >= deg2rad(a);
    if a == 180
        iletim(:) = false;
    end
    vo = vin .* iletim;
    io = vo / R;
    alphaRad = deg2rad(a);
    carpan = max(0, 1 - alphaRad/pi + sin(2*alphaRad)/(2*pi));
    vTeorik = kaynakRms * sqrt(carpan);
    vSayisal = sqrt(mean(vo.^2));
    iSayisal = sqrt(mean(io.^2));
    pSayisal = mean(vo .* io);
    gecikmeUs = 1e6 * a / (360*f);
    sonucTablo(k,:) = [a, gecikmeUs, vTeorik, vSayisal, ...
        abs(vTeorik - vSayisal), iSayisal, pSayisal];
end

basliklar = {'Aci_deg', 'Gecikme_us', 'Vrms_teorik_V', 'Vrms_sayisal_V', ...
    'Mutlak_hata_V', 'Irms_A', 'Ortalama_guc_W'};
T = array2table(sonucTablo, 'VariableNames', basliklar);
disp(T);
writetable(T, fullfile(sonuc, 'aci_rms_guc_matlab.csv'));

% 1) Tek kanal 90 derece: iki periyot
faz = mod(2*pi*f*t, pi);
vo90 = vin .* (faz >= pi/2);
sec = t < 2/f;
fig = figure('Color', 'w');
plot(t(sec)*1000, vin(sec), 'LineWidth', 1.2); hold on;
plot(t(sec)*1000, vo90(sec), 'LineWidth', 1.2);
grid on;
xlabel('Zaman (ms)'); ylabel('Gerilim (V)');
title('Tek kanal: 90 derece ideal faz acisi');
legend('Kaynak', 'Yuk', 'Location', 'northeast');
saveas(fig, fullfile(sonuc, 'tek_kanal_90_matlab.png'));

% 2) RMS: analitik - sayisal
fig = figure('Color', 'w');
plot(acilar, sonucTablo(:,3), 'o-', 'LineWidth', 1.2); hold on;
plot(acilar, sonucTablo(:,4), 'x--', 'LineWidth', 1.2);
grid on;
xlabel('Tetikleme acisi (derece)'); ylabel('RMS gerilim (V)');
title('Teorik ve sayisal RMS degerleri');
legend('Teorik', 'Sayisal', 'Location', 'northeast');
saveas(fig, fullfile(sonuc, 'rms_karsilastirma_matlab.png'));

% 3) Uc bagimsiz kanal
fig = figure('Color', 'w');
for kanal = 1:3
    subplot(3,1,kanal);
    vo = vin .* (faz >= deg2rad(ucKanalAci(kanal)));
    plot(t(sec)*1000, vo(sec), 'LineWidth', 1.2);
    ylabel('V (V)'); grid on;
    title(sprintf('Kanal %d: alfa=%d derece', kanal, ucKanalAci(kanal)));
end
xlabel('Zaman (ms)');
saveas(fig, fullfile(sonuc, 'uc_kanal_matlab.png'));

fprintf('\nMATLAB grafikleri ve CSV: %s\n', sonuc);
fprintf('Not: Bu ideal anahtar modelidir, PSpice BTA06 fiziksel modelinin yerine gecmez.\n');
