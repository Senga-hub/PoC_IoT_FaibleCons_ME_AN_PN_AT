# PoC_IoT_FaibleCons_ME_AN_PN_AT
Contexte/besoin du travail : Un Laboratoire électrique doit respecter des conditions de tests précises notamment l’humidité et la température de la pièce. La gestion de l’humidité et de la temperature doit être gérer de manière automatique.

## Listes des fonctions :

- [x] Détection de l’humidité et de la température
- [x] Afficher la température et l’humidité sur écran lcd(ne pas être allumé en permanence), dashboard depuis un feed avec des requêtes MQTT,
- [x] Mise en place d’un système d’alerte avec une LED rouge s’allumant lorsque les seuils défini sont dépassé ainsi qu’un buzzer sonore lorsque nous rentrons en état critique. Envoie d’un mail au personnel concerné automatique lorsque le seuil est dépassé. Si le système ne fonctionne plus on alerte aussi.
- [x] Stockage des données captées et optimisation de notre carte ainsi que sa consommation *Stocké sur AdaFruit*
- [ ] Pilotage chauffage et déshumidificateur en fonction des seuils
- [x] Configuration des seuils et alertes sur le dashboard.
- [x] Esp32 connecté sur le wifi

> [!NOTE]
> Vous pouvez accéder au [Dashboard Ada](https://io.adafruit.com/Nicolas_Perez/dashboards/miniprojet-iot) ici.
