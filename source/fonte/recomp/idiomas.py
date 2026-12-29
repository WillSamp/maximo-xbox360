"""Textos do jogo sem PS2: mensagens de salvamento e nomes de botao em ingles, frances, alemao e espanhol, na estrutura de linhas do ingles.
Devolve [(idioma na raiz 0x250b80, k, texto)]. Usado por empacotar.py."""
import textos
L = {'en': 0, 'fr': 2, 'es': 3, 'de': 4}
START = ('Press START button to continue.', 'Appuyez sur START pour continuer.', 'Pulsa START para continuar.', 'Drücken Sie START, um fortzufahren.')
VOLTA = ('Press ~^ ;button for previous menu.', 'Touche ~^ ;pour revenir au menu précédent.', 'Pulsa ~^ ; para volver al menú anterior.', '~^ ;-Taste: zurück zum vorigen Menü.')
DISP = ('The storage device', 'Le périphérique de stockage', 'El dispositivo de almacenamiento', 'Das Speichergerät'); SEMF = ('is unformatted.', "n'est pas formaté.", 'no tiene formato.', 'ist nicht formatiert.')
NADA = ('No save data present', 'Aucune sauvegarde', 'No hay datos guardados', 'Keine Spieldaten'); NELE = ('on the storage device.', 'sur le périphérique de stockage.', 'en el dispositivo de almacenamiento.', 'auf dem Speichergerät.')
DADOS = ('Game data on the storage device', 'Les données du périphérique', 'Los datos del dispositivo', 'Die Spieldaten auf dem Speichergerät'); RUIM = ('might be corrupted.', 'sont peut-être endommagées.', 'podrían estar dañados.', 'sind möglicherweise beschädigt.')
CHEIO = [('Insufficient space on the storage device.', 'Espace insuffisant sur le périphérique.', 'Espacio insuficiente en el dispositivo.', 'Nicht genug Platz auf dem Speichergerät.'), ('This game requires', 'Ce jeu nécessite', 'Este juego necesita', 'Zum Speichern werden'), ('at least 333KB of free space to save data.', 'au moins 333 Ko pour sauvegarder.', 'al menos 333 KB para guardar.', 'mind. 333 KB freier Platz benötigt.')]
SEM = ('No storage device found.', 'Aucun périphérique de stockage.', 'No hay dispositivo de almacenamiento.', 'Kein Speichergerät gefunden.')
TIRA = ('the storage device,', 'le périphérique de stockage,', 'el dispositivo de almacenamiento,', 'das Speichergerät nicht,'); DESL = ('reset, or switch off the console.', "ne l'éteignez pas non plus.", 'ni apagues la consola.', 'und schalten Sie die Konsole nicht aus.')
M = {48: ('To save your progress, you need', 'Pour sauvegarder, vous devez avoir', 'Para guardar, necesitas', 'Zum Speichern benötigen Sie'), 51: ('a storage device', 'un périphérique de stockage', 'un dispositivo de almacenamiento', 'ein Speichergerät'),
    54: ('with at least 333KB of free space.', "avec au moins 333 Ko d'espace libre.", 'con al menos 333 KB de espacio libre.', 'mit mind. 333 KB freiem Speicherplatz.'), 57: START, 60: DISP, 63: SEMF, 66: START, 69: NADA, 72: NELE, 75: START, 78: DADOS, 81: RUIM, 84: '', 87: DADOS, 90: RUIM, 93: VOLTA, 96: '', 99: DISP, 102: SEMF,
    105: ('Format storage device?', 'Formater le périphérique\xa0?', '¿Formatear el dispositivo?', 'Speichergerät formatieren?'), 108: ('YES', 'OUI', 'SÍ', 'JA'), 111: ('NO', 'NON', 'NO', 'NEIN'), 114: ('Press ~\\ ;button to execute.', 'Touche ~\\ ;pour confirmer.', 'Pulsa ~\\ ; para confirmar.', '~\\ ;-Taste: Bestätigen.'),
    117: ('Formatting storage device.', 'Formatage en cours.', 'Formateando el dispositivo.', 'Speichergerät wird formatiert.'), 120: ('Do not remove the device,', 'Ne retirez pas le périphérique,', 'No lo extraigas,', 'Entfernen Sie es nicht'), 123: DESL, 126: ('Format canceled.', 'Formatage annulé.', 'Formateo cancelado.', 'Formatierung abgebrochen.'),
    129: DISP, 132: SEMF, 135: VOLTA, 138: ('Format Successful.', 'Formatage réussi.', 'Formateo completado.', 'Formatierung erfolgreich.'), 141: CHEIO[0], 144: CHEIO[1], 147: CHEIO[2], 150: VOLTA, 153: SEM, 156: VOLTA, 159: '', 162: CHEIO[0], 165: CHEIO[1], 168: CHEIO[2], 171: START,
    174: ('Saving Data. Do not remove', 'Sauvegarde en cours. Ne retirez pas', 'Guardando los datos. No extraigas', 'Daten werden gespeichert. Entfernen Sie'), 177: TIRA, 180: DESL, 183: ('Save Successful.', 'Sauvegarde réussie.', 'Datos guardados.', 'Speichern erfolgreich.'),
    186: ('Format failed!', 'Échec du formatage\xa0!', '¡Error al formatear!', 'Formatierung gescheitert!'), 189: VOLTA, 192: ('Save failed!', 'Échec de la sauvegarde\xa0!', '¡Error al guardar!', 'Speichern gescheitert!'), 195: ('Load failed!', 'Échec du chargement\xa0!', '¡Error al cargar!', 'Laden gescheitert!'), 198: SEM,
    201: ('Loading Data. Do not remove', 'Chargement en cours. Ne retirez pas', 'Cargando los datos. No extraigas', 'Daten werden geladen. Entfernen Sie'), 204: TIRA, 207: DESL, 210: ('Please select game data.', 'Choisissez une sauvegarde.', 'Elige una partida guardada.', 'Wählen Sie einen Spielstand.'), 213: ('Press ~\\ ;button to load.', 'Touche ~\\ ;pour charger.', 'Pulsa ~\\ ; para cargar.', '~\\ ;-Taste: Laden.'), 216: VOLTA, 219: NADA, 222: NELE, 225: VOLTA}
def lista(iso):
    t = textos.Txt(iso); out = []
    for i, (n, r) in enumerate(L.items()):
        for k, v in M.items(): out.append((r, k, v if v == '' else v[i]))
        for k in range(0, textos.PALAVRAS, 3):
            if k in M: continue
            s = t.cs(t.at(t.raiz[n] + k * 4))
            if s and 'Memory Card (PS2)' not in s and ('SELECT' in s or s.startswith('R3')): out.append((r, k + (1 << 20), s.replace('SELECT', 'BACK').replace('R3', 'RS')))   # so o texto muda
    return out
if __name__ == '__main__':
    import sys
    for x in lista(sys.argv[1]): print(*x)
