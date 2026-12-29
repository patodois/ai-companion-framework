#pragma once
// Palavras de todo dia de cada lingua, escritas a mao: o suficiente para reconhecer uma frase curta. Um jogo pode mandar as dele (docs/PROTOCOL.md).
namespace lingua
{
	struct Comuns
	{
		const wchar_t *codigo, *palavras;
	};
	constexpr Comuns COMUNS[]{
		{ L"en", L" a about all am an and any are as at attack away back be been behind but can can't close come could did die do does don't down drop em fight fighting follow for from get give go good had has have he hello her here hey him his hold home how i i'm if in is it it's its just keep kill later let let's like look me my nice no not nothing now of off on open or our over per please pour she shoot should so some something son stand stay stick stop take ten thank thanks that the their them there these they this those to trade um up us use wait was we wear were what when where which who why will with would yes you you're your " },
		{ L"pt", L" a abra abre agora ainda ali aquela aquele aqui aquilo as ataque atire bem boa bom cadê casa com como da das de dia do dos dê e ela elas ele eles em espera espere essa esse esta este está estão eu feche fica fique isso isto longe lugar lá mais mate me meu minha muito na nao nas no nos não nós o obrigada obrigado oi olha olhe olá onde os ou para pare pega pegue perto por porque porta pra pro qual quando que quem quê se segue sem siga sim são te tem tudo um uma vamos vem venha voce você vocês volta volte vá é " },
		{ L"es", L" abre ahora allí aquello aquí ataca buena bueno buenos casa cierra coge como con cuál cuándo cómo de del dispara dispares donde días dónde el ella ellos en es esa ese eso espera espere esta este esto está están estás gracias hola la las los lugar mata me mi mira muy más no nosotros o para por puerta que quien quién qué quédate se sigue sin son sí sígueme te todavía toma tu tú un una usted vamos ven vuelve vámonos y yo él " },
		{ L"fr", L" allez allons arrête attaque attendez attends avec bien bon bonjour bonne ce ces cette comment dans de des du elle elles en encore est et ferme ici il ils je la le les là ma maintenant maison me merci moi mon ne non nous ou oui ouvre où pas porte pour pourquoi prends quand que quel quelle qui quoi regarde reste reviens salut sans se sont suis te tire toi très tu tue un une va vas viens vous ça " },
		{ L"de", L" an auf bist bleib danke das dem den der dich die dies diese dieser dir dort du ein eine er es folge für geh geht greif gut guten hallo halt haus hier ich im in ist ja jetzt kein komm mach mein meine mich mir mit nein nicht nimm noch oder ohne schau schieß sehr sie sieh sind tag töte tür und von wann warte warum was welche wer wie wir wo zu zurück öffne " },
		{ L"it", L" adesso ancora andiamo apri aspetta attacca bene buona buongiorno buono casa che chi chiudi ciao come con cosa del della di dove e fermati gli grazie guarda i il in io la le lei lo loro lui lì mi mia mio molto nel no noi non o per perché porta prendi qua quale quando quella quello questa questo qui resta segui seguimi sei senza si sono spara stai sì ti torna tu uccidi un una vieni è " },
		{ L"pl", L" atakuj bardzo chodź cię co czekaj cześć daj dla dlaczego do dobry dobrze dom drzwi dzień dzięki dziękuję gdzie i idziemy idź ja jak jest jesteś jeszcze kiedy kto mam masz mnie mną moja my mój na nie od on ona oni otwórz patrz po proszę się spójrz strzelaj stój są ta tak tam te ten teraz to tu tutaj ty w weź wracaj wy z za zabij zamknij zostań że " },
	};
}
